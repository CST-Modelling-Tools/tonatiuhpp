"""Reproducible, non-destructive preparation of explicitly pinned dependencies."""

import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile


def _git(source, *args, env=None):
    return subprocess.check_output(
        ["git", "-C", str(source), *args], env=env, text=True
    ).strip()


def _apply_patch(source, patch, mode, env=None):
    # Managed patches use LF-formatted unified diffs.
    # Normalize Windows checkout line endings before passing to Git.
    data = patch.read_bytes().replace(b"\r\n", b"\n")
    subprocess.run(
        ["git", "-C", str(source), "apply", mode, "--unidiff-zero", "-"],
        input=data, env=env, check=True,
    )


def _patch_paths(dep, third_party):
    paths = []
    for name in dep.get("patches", []):
        path = (third_party / name).resolve()
        if not path.is_relative_to(third_party.resolve()) or not path.is_file():
            raise ValueError(f"Invalid dependency patch: {name}")
        paths.append(path)
    return paths


def dependency_fingerprint(dep, third_party, config, native_flags, upstream=()):
    """Include exact patch bytes, build settings and preceding managed deps."""
    payload = {
        "dependency": dep, "config": config, "native": native_flags,
        "patches": [hashlib.sha256(p.read_bytes()).hexdigest()
                    for p in _patch_paths(dep, third_party)],
        "upstream": list(upstream),
    }
    return hashlib.sha256(json.dumps(payload, sort_keys=True).encode()).hexdigest()


def prepare_pinned_source(dep, source, third_party):
    """Apply patches to the index and worktree, accepting only the exact result.

    Refuse to overwrite local changes, including untracked files. Managed
    patches use zero-context diffs against an exact full commit ID.
    """
    revision = dep["revision"]
    if not re.fullmatch(r"[0-9a-f]{40}", revision):
        raise ValueError(f"{dep['name']}: revision must be a full Git SHA")
    patches = _patch_paths(dep, third_party)
    if not source.exists():
        source.parent.mkdir(parents=True, exist_ok=True)
        subprocess.run(["git", "clone", "--no-checkout", dep["repo"], str(source)],
                       check=True)
        subprocess.run(["git", "-C", str(source), "checkout", "--detach", revision],
                       check=True)
        subprocess.run(["git", "-C", str(source), "submodule", "update",
                        "--init", "--recursive"], check=True)

    def dirty_error():
        return RuntimeError(f"{dep['name']}: existing source does not match the "
                            f"managed revision and patches: {source}. "
                            "Preserve or move this checkout before rebuilding.")

    if _git(source, "rev-parse", "HEAD") != revision:
        # Never switch a developer's existing working tree automatically.
        raise dirty_error()

    if _git(source, "diff", "--name-only", "--ignore-submodules=none") or _git(
            source, "ls-files", "--others", "--exclude-standard"):
        raise dirty_error()
    if any(line.startswith(("-", "+", "U")) for line in
           _git(source, "submodule", "status", "--recursive").splitlines()):
        raise dirty_error()

    # Build the authoritative expected Git tree in an independent index.
    with tempfile.TemporaryDirectory() as tmp:
        env = dict(os.environ, GIT_INDEX_FILE=str(Path(tmp) / "index"))
        _git(source, "read-tree", revision, env=env)
        for patch in patches:
            _apply_patch(source, patch, "--cached", env=env)
        expected = _git(source, "write-tree", env=env)

    actual = _git(source, "write-tree")
    if actual == expected:
        return
    if actual != _git(source, "rev-parse", "HEAD^{tree}"):
        raise dirty_error()
    for patch in patches:
        _apply_patch(source, patch, "--index")
    if _git(source, "write-tree") != expected:
        raise dirty_error()
