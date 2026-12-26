#!/usr/bin/env bash
# Build the pinned Filament SDK on the same Linux baseline as the viewer.
# Do not install system-wide or modify the production dependency tree.
set -euo pipefail

readonly revision=7784a775b8ccc6ef5c88570c405384dd13924970
readonly repo=https://github.com/google/filament.git
sdk=${1:?Usage: build_linux_sdk.sh SDK_DIRECTORY EVIDENCE_DIRECTORY}
evidence=${2:?Missing evidence directory}
mkdir -p "$evidence"
sdk="$(realpath -m "$sdk")"
evidence="$(realpath "$evidence")"

if [[ "$(uname -s)" != Linux || "$(uname -m)" != x86_64 ]]; then
    echo "Expected Linux x86_64" >&2
    exit 1
fi
# The CI cache contains the installation, never a partial build directory.
if [[ ! -e "$sdk" ]]; then
    work="$(mktemp -d)"
    trap 'rm -rf -- "$work"' EXIT
    git init -q "$work/source"
    git -C "$work/source" remote add origin "$repo"
    git -C "$work/source" fetch --depth 1 origin "$revision"
    git -C "$work/source" checkout --detach FETCH_HEAD
    test "$(git -C "$work/source" rev-parse HEAD)" = "$revision"

    cmake -S "$work/source" -B "$work/build" -G Ninja \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_C_COMPILER=clang-17 -DCMAKE_CXX_COMPILER=clang++-17 \
        -DCMAKE_INSTALL_PREFIX="$sdk" \
        -DFILAMENT_SUPPORTS_OPENGL=ON -DFILAMENT_SUPPORTS_VULKAN=ON \
        -DFILAMENT_SUPPORTS_WEBGPU=OFF -DFILAMENT_BUILD_FILAMAT=ON \
        -DFILAMENT_SKIP_SAMPLES=ON -DFILAMENT_SKIP_SDL2=ON \
        -DFILAMENT_BUILD_TESTING=OFF
    cmake --build "$work/build" --parallel 3
    cmake --install "$work/build"
    printf '%s\n' "$revision" > "$sdk/source-revision.txt"
fi

# Check the installed SDK even on a cache hit; execute matc to detect an
# incompatible dynamic loader before the prototype is configured.
test "$(cat "$sdk/source-revision.txt")" = "$revision"
test -f "$sdk/include/filament/Engine.h"
test -x "$sdk/bin/matc"
for lib in filament backend bluegl bluevk filabridge filaflat utils geometry smol-v ibl abseil; do
    test -f "$sdk/lib/x86_64/lib${lib}.a"
done
"$sdk/bin/matc" --version | tee "$evidence/matc-version.txt"
{
    printf 'source=%s\ntag=v1.82.0\nrevision=%s\n' "$repo" "$revision"
    printf 'sdk_origin=local_source_build\n'
    getconf GNU_LIBC_VERSION
    clang++-17 --version
    cmake --version
    sha256sum "$sdk/bin/matc" "$sdk/lib/x86_64/"*.a
} > "$evidence/sdk-source-provenance.txt"
if [[ -n "${GITHUB_ENV:-}" ]]; then
    printf 'FILAMENT_CI_SDK=%s\n' "$sdk" >> "$GITHUB_ENV"
fi
