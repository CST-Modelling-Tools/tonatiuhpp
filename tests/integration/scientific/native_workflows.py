"""Existing native CLI and canonical photon comparison, without a legacy runtime."""
import argparse
import json
from pathlib import Path
import subprocess
import sys
import tempfile


def run(cli, *args, cwd):
    process = subprocess.run([str(cli), *map(str, args)], cwd=cwd,
                             text=True, capture_output=True, timeout=120)
    if process.returncode:
        raise RuntimeError(f"{args}: {process.stdout}\n{process.stderr}")
    return process.stdout


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cli", type=Path, required=True)
    parser.add_argument("--root", type=Path, required=True)
    args = parser.parse_args()
    cli, root = args.cli.resolve(), args.root.resolve()
    sys.path.insert(0, str(root / "tests/scientific"))
    from compare_photon_exports import read_export
    fixtures = root / "tests/scientific/fixtures"
    cases = [
        (root / "examples/benchmarks/cylinder.tnhpp", False),
        (fixtures / "specular-two-reflections.tnhpp", False),
        (fixtures / "fresnel-two-surface.tnhpp", False),
        (fixtures / "one-axis-tracker.tnhpp", True),
    ]
    with tempfile.TemporaryDirectory(prefix="tonatiuhpp-native-") as directory:
        work = Path(directory)
        for i, (scene, track) in enumerate(cases):
            rays, seed = 12000, 12345
            run(cli, "validate-scene", scene, cwd=work)
            a, b = work / f"{i}-direct", work / f"{i}-script"
            a.mkdir()
            b.mkdir()
            cmd = ["trace-scene", scene, "--rays", rays, "--seed", seed,
                   "--photon-export-dir", a]
            if track:
                cmd.append("--update-trackers")
            assert "scientific_backend: native" in run(cli, *cmd, cwd=work)
            options = {"scene": str(scene), "rays": rays, "seed": seed,
                       "noExport": False, "photonExportDir": str(b),
                       "updateTrackers": track}
            script = work / "repeat.tnhpps"
            # Capture complete energy accounting from the actual scripting API,
            # then compare no-export and recording modes exactly.
            script.write_text(
                "var opts = " + json.dumps(options) + ";\n"
                "var withExport = tn.traceScene(opts);\n"
                "delete opts.photonExportDir; opts.noExport = true;\n"
                "var withoutExport = tn.traceScene(opts);\n"
                "for (var key of ['rays_traced','surface_absorbed','air_absorbed',"
                "'escaped','power_per_ray','sun_aperture_area']) {"
                " if (withExport[key] !== withoutExport[key]) throw Error(key); }\n"
                "if (withExport.scientific_backend !== 'native' || "
                "withExport.surface_absorbed + withExport.air_absorbed + "
                "withExport.escaped !== opts.rays) throw Error('energy budget');\n"
                , encoding="utf-8")
            run(cli, "run-script", script, cwd=work)
            ar, ap, ac, _ = read_export(a)
            br, bp, bc, _ = read_export(b)
            if not ac or ac != bc or ar != br or ap != bp:
                raise RuntimeError(f"Native photon mismatch: {scene}")
            print(f"{scene.name}: {ac} exact canonical photon records, energy budget conserved")
        # Validate the actual field with the same reader as the graphical app.
        run(cli, "validate-scene", root / "examples/benchmarks/benchmark_heliostat_field_v1.tnhpp", cwd=work)
    print("Native CLI/scientific scripting/export workflows passed.")


if __name__ == "__main__":
    main()
