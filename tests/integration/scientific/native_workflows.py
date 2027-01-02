"""Existing native CLI and canonical photon comparison, without a legacy runtime."""
import argparse
import json
import math
from pathlib import Path
import subprocess
import sys
import tempfile


def run(cli, *args, cwd):
    process = subprocess.run([str(cli), *map(str, args)], cwd=cwd,
                             text=True, capture_output=True, timeout=120)
    if process.returncode:
        raise RuntimeError(f"{args} (exit {process.returncode}): {process.stdout}\n{process.stderr}")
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
        # The editor runs its unsaved text, not the existing file. Relative
        # I/O still resolves from the logical source path rather than cwd.
        source_dir = work / "script source"
        source_dir.mkdir()
        original = source_dir / "example.tnhpps"
        saved = b"throw Error('saved text must not execute');\n"
        original.write_bytes(saved)
        source = "print('editor buffer'); tn.writeJson('relative.json', {value: 7});"
        process = subprocess.run(
            [str(cli), "run-script", str(original), "--stdin"],
            input=source, encoding="utf-8", capture_output=True, cwd=work, timeout=30)
        if process.returncode or "editor buffer" not in process.stdout:
            raise RuntimeError(f"Editor-source execution failed: {process.stdout}\n{process.stderr}")
        if original.read_bytes() != saved or json.loads(
                (source_dir / "relative.json").read_text(encoding="utf-8")) != {"value": 7}:
            raise RuntimeError("Editor-source execution overwrote source or changed relative path resolution")
        untitled = source_dir / "untitled.tnhpps"
        process = subprocess.run(
            [str(cli), "run-script", str(untitled), "--stdin"],
            input="print('untitled buffer');", encoding="utf-8", capture_output=True, cwd=work, timeout=30)
        if process.returncode or "untitled buffer" not in process.stdout or untitled.exists():
            raise RuntimeError(f"Untitled editor-source execution failed: {process.stdout}\n{process.stderr}")
        # Execute the shipped bounded legacy fixtures unchanged. Work-tree
        # files and installed examples must never receive test artifacts.
        for name in ("script_sun_position", "script_gui_headless_interception",
                     "script_flux_shared_backend", "script_tracker_preparation_repeatability"):
            fixture_dir = work / name
            fixture_dir.mkdir()
            fixture = fixture_dir / (name + ".tnhpps")
            fixture.write_bytes((root / "tests/scripts" / fixture.name).read_bytes())
            run(cli, "run-script", fixture, cwd=work)
            if name == "script_flux_shared_backend":
                # The fixture is a horizontal absorber illuminated from above.
                for side in ("front", "back"):
                    path = fixture_dir / ("script_flux_" + side + ".txt")
                    rows = [list(map(float, line.split()))
                            for line in path.read_text(encoding="utf-8-sig").splitlines()]
                    if len(rows) != 8 or any(len(row) != 8 for row in rows):
                        raise RuntimeError(f"{path}: expected an 8x8 flux grid")
                    cells = [value for row in rows for value in row]
                    if any(not math.isfinite(value) or value < 0 for value in cells):
                        raise RuntimeError(f"{path}: invalid flux values")
                    if (side == "front" and not any(value > 0 for value in cells)) or (
                            side == "back" and any(value != 0 for value in cells)):
                        raise RuntimeError(f"{path}: unexpected flux for {side} side")
        # Check the GUI/CLI transaction with actual native authoring, not a
        # mock scene, and confirm invalid scripts never publish a revision.
        initial = root / "examples/benchmarks/cylinder.tnhpp"
        revision = work / "editor-output.tnhpp"
        editor = source_dir / "authoring.tnhpps"
        source = """
tn.Clear();
var root = new NodeObject;
root.setName('Script');
var receiver = root.createNode('Receiver');
var shape = receiver.createShape();
shape.insertSurface('Planar');
shape.insertProfile('Box').setParameter('uSize','2');
shape.insertMaterial('Absorber');
tn.InsertScene(root);
receiver.setParameter('translation','0 0 1');
if(receiver.getParameter('translation') !== '0 0 1') throw Error('live node readback');
tn.ChangeSunPosition(180,90);
var power=tn.FindInterception('//Node/Script/Receiver/Shape',4096);
if(!(power>0 && isFinite(power))) throw Error('invalid interception');
"""
        arguments = [str(cli), "run-script", str(editor), "--stdin",
                     "--scene-input", str(initial), "--scene-base", str(initial.parent),
                     "--scene-output", str(revision)]
        process = subprocess.run(arguments, input=source, encoding="utf-8",
                                 capture_output=True, cwd=work, timeout=120)
        if process.returncode:
            raise RuntimeError(f"Native scene authoring: {process.stdout}\n{process.stderr}")
        if not revision.is_file() or revision.read_bytes()==initial.read_bytes():
            raise RuntimeError("Script did not return an edited scene.")
        run(cli, "validate-scene", revision, cwd=work)
        invalid = work / "rejected.tnhpp"
        process = subprocess.run(arguments[:-1]+[str(invalid)], input=source+"throw Error('abort');",
                                 encoding="utf-8", capture_output=True, cwd=work, timeout=120)
        if not process.returncode or invalid.exists():
            raise RuntimeError("Failed script published an edited scene.")
        # The real example that reported the Clear error. No source rewrite.
        fresnel = root / "examples/facilities/Fresnel/Fresnel.tnhpps"
        generated = work / "fresnel.tnhpp"
        run(cli, "run-script", fresnel, "--scene-output", generated, cwd=work)
        run(cli, "validate-scene", generated, cwd=work)
        # The shipped SolarPILOT CSV omits the Template column and has a
        # partial final group. Verify the actual example, not synthesized data.
        solar = root / "examples/facilities/SolarPilot"
        solar_scene = work / "solarpilot.tnhpp"
        output = run(cli, "run-script", solar / "makeField.tnhpps",
                     "--scene-output", solar_scene, cwd=work)
        if "Total heliostats: 100" not in output:
            raise RuntimeError("SolarPILOT example did not construct all 100 heliostats")
        run(cli, "validate-scene", solar_scene, cwd=work)
        run(cli, "trace-scene", solar_scene, "--rays", 10000, "--seed", 12345,
            "--update-trackers", "--no-export", cwd=work)
        # Validate the actual field with the same reader as the graphical app.
        run(cli, "validate-scene", root / "examples/benchmarks/benchmark_heliostat_field_v1.tnhpp", cwd=work)
    print("Native CLI/scientific scripting/export workflows passed.")


if __name__ == "__main__":
    main()
