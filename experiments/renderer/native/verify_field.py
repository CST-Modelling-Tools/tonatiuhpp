"""Check frozen tracker poses and real field completeness against the production CLI."""
import argparse
from collections import Counter
import json
import math
from pathlib import Path
import subprocess
import tempfile

from verify_extraction import close_vec, digest, export, require, validate_schema


def frozen_oracle(data):
    validate_schema(data)
    panels = data["instances"]
    trackers = data["tracker_controls"]
    require(len(panels) == 2 and len(trackers) == 2, "frozen fixture occurrence counts")
    require(len(data["meshes"]) == 1, "shared saved panel mesh")
    require([t["enabled"] for t in trackers] == [True, False], "enabled/disabled controls")
    require([t["child_rows"] for t in trackers] == [[0, 0], [1, 0]], "control row paths")
    require([p["child_rows"] for p in panels] == [[0, 1, 0, 0], [1, 1, 0, 0]],
            "authored rows must not be renumbered when trackers are skipped")
    require(panels[0]["id"] != panels[1]["id"], "shared instances need distinct IDs")

    # The deliberately conflicting target angles must not replace the authored
    # rotations. Compute the expected local-to-world basis independently.
    a = panels[0]["affine"]
    close_vec(a["origin"], [10, 20, 2.5])
    c, s = math.cos(math.radians(30)), math.sin(math.radians(30))
    close_vec(a["x"], [c, 0, -s])
    close_vec(a["y"], [0, 1, 0])
    close_vec(a["z"], [s, 0, c])
    a = panels[1]["affine"]
    close_vec(a["origin"], [-15, 5, 4])
    c = math.sqrt(.5)
    close_vec(a["x"], [1, 0, 0])
    close_vec(a["y"], [0, c, -c])
    close_vec(a["z"], [0, c, c])


def find_one(rows, suffix):
    matches = [row for row in rows if row["url"].endswith(suffix)]
    require(len(matches) == 1, f"expected one {suffix}, got {len(matches)}")
    return matches[0]


def catalog(cli, scene, output):
    result = subprocess.run([str(cli), "list-surfaces", str(scene), "--output", str(output)],
                            capture_output=True, text=True, errors="replace", timeout=240)
    require(result.returncode == 0, f"catalog failed: {result.stdout}\n{result.stderr}")
    rows = json.loads(output.read_text(encoding="utf-8"))["surfaces"]
    return Counter({row["surface_url"]: row["occurrence_count"] for row in rows})


def field_oracle(data, expected):
    validate_schema(data)
    instances = data["instances"]
    trackers = data["tracker_controls"]
    actual = Counter(i["url"] for i in instances)
    require(actual == expected, f"field catalog mismatch: missing {expected-actual}, extra {actual-expected}")
    require(len(trackers) > 10, "expected representative tracked field")
    require(len(instances) > len(trackers), "expected mirrors and additional plant geometry")
    # H030 is the first actual benchmark heliostat. These constants come
    # directly from its saved project transforms, not from either extractor.
    panel = find_one(instances, "/H030/primary/secondary/facet/Shape")
    pylon = find_one(instances, "/H030/pylon/Shape")
    tracker = find_one(trackers, "/H030/Tracker")
    require(tracker["enabled"] is True, "H030 enabled tracker")
    require("Parabolic" in panel["shape_type"] and "Cylinder" in pylon["shape_type"],
            "H030 mirror and pylon shape types")
    sun = data["world"]["sun"]
    close_vec([sun["azimuth_deg"], sun["elevation_deg"]], [180,67])
    camera = data["world"]["camera"]
    require(camera["perspective"] is True, "field saved perspective")
    close_vec(camera["position"], [-543.149,-151.17,260.636], 1e-4)
    close_vec([camera["azimuth_deg"], camera["elevation_deg"], camera["angle_deg"], camera["orthographic_height_m"]],
              [54.3186,-25.9,30,1000], 1e-4)
    terrain = data["world"]["terrain"]
    close_vec(terrain["min"], [-344,0,0])
    close_vec(terrain["max"], [344,360,0])
    require(terrain["fill"], "field authored filled terrain")
    close_vec(data["appearances"][panel["appearance"]], [.05,.05,.05,1])
    close_vec(data["display_materials"][panel["appearance"]]["ambient"], [.65,.72,.79])
    require(data["display_materials"][panel["appearance"]]["finish"] == "mirror", "H030 mirror finish")
    require(data["display_materials"][pylon["appearance"]]["finish"] == "matte", "H030 pylon finish")
    mirrors = sum(data["display_materials"][i["appearance"]]["finish"] == "mirror" for i in instances)
    require(mirrors > 10 and mirrors < len(instances), "field mirror/nonmirror differentiation")
    print(f"PASS: {mirrors} opaque mirror display occurrences; other surfaces remain matte")
    a = panel["affine"]
    c, s = math.cos(math.radians(25.2529)), math.sin(math.radians(25.2529))
    close_vec(a["origin"], [0, 40.3538, 2.5], 1e-5)
    close_vec(a["x"], [1, 0, 0])
    close_vec(a["y"], [0, c, s])
    close_vec(a["z"], [0, -s, c])
    a = pylon["affine"]
    close_vec(a["origin"], [0, 40.3538, 0], 1e-5)
    close_vec(a["x"], [.2, 0, 0])
    close_vec(a["y"], [0, .2, 0])
    close_vec(a["z"], [0, 0, 1])
    require(any(abs(p[2]) > 1e-5 for p in data["meshes"][panel["mesh"]]["positions"]),
            "saved curved facet must not become planar")
    require(len(data["meshes"][pylon["mesh"]]["triangles"]) > 6, "cylindrical pylon missing")
    print(f"PASS: {len(instances)} shape occurrences match the production surface catalog; "
          f"{len(trackers)} passive tracker controls; {len(data['meshes'])} display meshes; "
          f"H030 saved pose and pylon verified", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("exe", "cli", "frozen", "field"):
        parser.add_argument("--" + name, type=Path, required=True)
    args = parser.parse_args()
    exe, cli = args.exe.resolve(), args.cli.resolve()
    frozen, field = args.frozen.resolve(), args.field.resolve()
    with tempfile.TemporaryDirectory(prefix="tonatiuhpp-field-") as temp:
        root = Path(temp)
        before = digest(frozen)
        frozen_data = export(exe, frozen, root / "frozen.json")
        frozen_oracle(frozen_data)
        require(frozen_data == export(exe, frozen, root / "frozen-repeat.json"),
                "frozen tracker extraction must be deterministic")
        require(digest(frozen) == before, "frozen fixture changed")
        print("PASS: enabled and disabled trackers retain their saved poses", flush=True)

        # A tracker with external OBJ display geometry is not a passive node.
        # Reject the entire snapshot rather than silently losing its geometry.
        unsupported = root / "unsupported-tracker.tnhpp"
        authored = frozen.read_text(encoding="utf-8")
        modified = authored.replace("enabled TRUE", 'enabled TRUE\n            shape "not-exported.obj"', 1)
        require(modified != authored, "negative fixture transformation")
        unsupported.write_text(modified, encoding="utf-8")
        out = root / "unsupported.json"
        result = subprocess.run([str(exe), str(unsupported), str(out)],
                                capture_output=True, text=True, errors="replace", timeout=40)
        require(result.returncode != 0 and not out.exists() and
                "Tracker display mesh or descendants are unsupported" in result.stderr,
                f"tracker with OBJ must be rejected explicitly: {result.stdout}\n{result.stderr}")
        print("PASS: imported tracker display mesh fails closed", flush=True)

        before = digest(field)
        expected = catalog(cli, field, root / "catalog.json")
        field_oracle(export(exe, field, root / "field.json", timeout=240), expected)
        require(digest(field) == before, "benchmark source scene changed")
        print("PASS: benchmark project SHA-256 unchanged", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
