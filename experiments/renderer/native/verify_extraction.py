"""Independent fixture oracle for the opt-in native extraction experiment."""
import argparse
import hashlib
import json
import math
from pathlib import Path
import subprocess
import tempfile


def require(condition, message):
    if not condition:
        raise AssertionError(message)


def close_vec(actual, expected, tolerance=2e-6):
    require(len(actual) == len(expected) and all(
        math.isclose(a, b, rel_tol=0, abs_tol=tolerance)
        for a, b in zip(actual, expected)), f"{actual} != {expected}")


def apply_affine(a, p):
    return [a["origin"][k] + sum(a[axis][k] * value
            for axis, value in zip("xyz", p)) for k in range(3)]


def validate_schema(data):
    require(data["schema"] == "tonatiuhpp.visualization-snapshot.v4", "schema")
    require(data["tracker_policy"] == "saved_transforms_no_solve", "tracker policy")
    world = data["world"]
    sun, terrain = world["sun"], world["terrain"]
    camera = world["camera"]
    if camera is not None:
        require(isinstance(camera["perspective"], bool), "saved camera projection")
        require(len(camera["position"]) == 3 and
                all(math.isfinite(x) for x in camera["position"] +
                    [camera["azimuth_deg"], camera["elevation_deg"], camera["angle_deg"], camera["orthographic_height_m"]]),
                "saved camera values")
        require(0 < camera["angle_deg"] < 180 and .001 <= camera["orthographic_height_m"] <= 1e9,
                "saved camera range")
    az, el = map(math.radians, [sun["azimuth_deg"], sun["elevation_deg"]])
    close_vec(sun["ray_direction"], [-math.sin(az)*math.cos(el),
                                    -math.cos(az)*math.cos(el), -math.sin(el)])
    require(sun["dni_w_m2"] >= 0, "Sun irradiance")
    require(isinstance(terrain["grid"], bool) and isinstance(terrain["fill"], bool), "World flags")
    require(all(v > 0 for v in terrain["steps"] + terrain["divisions"]), "World grid steps")
    require(len(data["display_materials"]) == len(data["appearances"]), "legacy material count")
    for mat, rgba in zip(data["display_materials"], data["appearances"]):
        require(mat["finish"] in ("matte", "mirror") and (mat["finish"] != "mirror" or rgba[3] == 1),
                "invalid display finish")
        require(all(0 <= x <= 1 for k in ("ambient", "specular", "emissive") for x in mat[k])
                and 0 <= mat["shininess"] <= 1, "legacy color ranges")
    ids, paths = set(), set()
    for inst in data["instances"]:
        require(inst["id"] not in ids, "duplicate ID")
        ids.add(inst["id"])
        path = tuple(inst["child_rows"])
        require(path not in paths, "duplicate occurrence row path")
        paths.add(path)
        require(0 <= inst["mesh"] < len(data["meshes"]), "invalid mesh reference")
        require(0 <= inst["appearance"] < len(data["appearances"]), "invalid appearance")
        require(all(inst[k] is True for k in ("selectable", "casts_shadows", "receives_shadows")),
                "visual policy")
        require(all(math.isfinite(x) for v in inst["affine"].values() for x in v), "nonfinite transform")
    for tracker in data["tracker_controls"]:
        path = tuple(tracker["child_rows"])
        require(path not in paths, "tracker row path collides with another occurrence")
        paths.add(path)
        require(isinstance(tracker["enabled"], bool) and isinstance(tracker["url"], str),
                "invalid passive tracker metadata")
    for mesh in data["meshes"]:
        p, t = mesh["positions"], mesh["triangles"]
        require(p and t and len(t) % 3 == 0, "missing triangles")
        require(all(isinstance(i, int) and 0 <= i < len(p) for i in t), "bad index")
        require(all(len(v) == 3 and all(math.isfinite(x) for x in v) for v in p), "bad vertices")
        normals = mesh["normals"]
        require(len(normals) == len(p), "normal count")
        require(all(len(n) == 3 and all(math.isfinite(x) for x in n) and
                    abs(sum(x*x for x in n)-1) < 1e-5 for n in normals), "invalid normal")


def shared_oracle(data):
    validate_schema(data)
    require(not data["tracker_controls"], "unexpected tracker controls")
    instances = data["instances"]
    require(len(instances) == 3 and len(data["meshes"]) == 1 and len(data["appearances"]) == 1,
            "shared kit must have one mesh but three occurrences")
    require([i["child_rows"] for i in instances] == [[0, 0], [0, 1], [1, 0]], "row paths")
    require(instances[0]["url"] == instances[1]["url"], "fixture must exercise ambiguous URLs")
    require(instances[0]["id"] != instances[1]["id"], "same URL is not same occurrence")
    require(instances[2]["url"] != instances[0]["url"], "different parents")
    close_vec(data["appearances"][0], [.2, .4, .6, .75])
    close_vec(data["world"]["terrain"]["min"], [80,185,0])
    close_vec(data["world"]["terrain"]["max"], [115,220,0])
    mesh = data["meshes"][0]
    require(len(mesh["positions"]) == 4 and len(mesh["triangles"]) == 6, "planar quad topology")
    expected = {(x, y, 0) for x in (-2, 2) for y in (-1, 1)}
    require({tuple(p) for p in mesh["positions"]} == expected, "profile dimensions")
    require(all(abs(abs(n[2])-1)<1e-6 for n in mesh["normals"]), "planar display normals")
    for n, inst in enumerate(instances):
        a = inst["affine"]
        if n < 2:
            close_vec(a["origin"], [102, 206, 15])
            close_vec(a["x"], [0, 3, 0])
            close_vec(a["y"], [-2, 0, 0])
        else:
            close_vec(a["origin"], [92, 200, 7])
            close_vec(a["x"], [2, 0, 0])
            close_vec(a["y"], [0, 3, 0])
        close_vec(a["z"], [0, 0, 4])
        world = [apply_affine(a, p) for p in mesh["positions"]]
        for k, s in enumerate((4, 12, 0) if n < 2 else (8, 6, 0)):
            close_vec([max(p[k] for p in world) - min(p[k] for p in world)], [s], 1e-5)


def cylinder_oracle(data):
    validate_schema(data)
    require(not data["tracker_controls"], "unexpected tracker controls")
    require(len(data["instances"]) == 1 and len(data["meshes"]) == 1, "cylinder count")
    inst = data["instances"][0]
    require("Cylinder" in inst["shape_type"], "not a cylinder")
    a = inst["affine"]
    close_vec(a["origin"], [0, 0, 1])
    close_vec(a["x"], [.2, 0, 0])
    close_vec(a["y"], [0, 0, .2])
    close_vec(a["z"], [0, -.2, 0])
    p = data["meshes"][0]["positions"]
    require(len(p) > 4 and len(data["meshes"][0]["triangles"]) > 6, "not a curved mesh")
    for x, y, z in p:
        close_vec([math.hypot(x, y), abs(z)], [1., .5])
    require(all(abs(abs(x*n[0]+y*n[1])-1)<1e-5 and abs(n[2])<1e-5
                for (x,y,_),n in zip(p,data["meshes"][0]["normals"])), "radial cylinder normals")
    require(any(v[2] < 0 for v in p) and any(v[2] > 0 for v in p), "both axial ends")


def shadow_oracle(data):
    validate_schema(data)
    sun, terrain = data["world"]["sun"], data["world"]["terrain"]
    close_vec([sun["azimuth_deg"], sun["elevation_deg"]], [0,45])
    camera = data["world"]["camera"]
    require(camera["perspective"] is True, "saved perspective fixture")
    close_vec(camera["position"], [5,-25,25])
    close_vec([camera["azimuth_deg"], camera["elevation_deg"], camera["angle_deg"], camera["orthographic_height_m"]],
              [0,-45,45,32])
    close_vec(sun["ray_direction"], [0,-math.sqrt(.5),-math.sqrt(.5)])
    require(terrain["fill"] and terrain["grid"], "ground and grid enabled")
    close_vec(terrain["min"], [-15.7,-15.4,0])
    close_vec(terrain["max"], [15.6,15.8,0])
    inst = data["instances"]
    require(len(inst)==3 and len(data["meshes"])==1, "three shared opaque panels")
    for i, expected in zip(inst, [[0,4,4],[0,1,2],[10,2,2]]):
        close_vec(i["affine"]["origin"], expected)
    close_vec(data["appearances"][0], [.05,.05,.05,1])
    mat = data["display_materials"][0]
    close_vec(mat["ambient"], [.65,.72,.79])
    close_vec(mat["specular"], [.3,.25,.2])
    close_vec([mat["shininess"]], [.5])
    ray = sun["ray_direction"]
    mesh = data["meshes"][inst[0]["mesh"]]
    corners = [apply_affine(inst[0]["affine"], p) for p in mesh["positions"]]
    def project(p, z):
        t = (z-p[2])/ray[2]
        return [p[k]+t*ray[k] for k in range(3)]
    ground = [project(p, 0) for p in corners]
    close_vec([sum(p[k] for p in ground)/len(ground) for k in range(3)], [0,0,0])
    upper = [project(p, 2) for p in corners]
    lower = [apply_affine(inst[1]["affine"], p) for p in mesh["positions"]]
    overlap = math.prod(max(0, min(max(p[k] for p in upper), max(p[k] for p in lower)) -
        max(min(p[k] for p in upper), min(p[k] for p in lower))) for k in range(2))
    close_vec([overlap], [19.68], 1e-5)
    print("PASS: native analytic shadow fixture, H0 ground projection and H1 overlap 19.68 m2")


def reflective_oracle(data):
    validate_schema(data)
    instances = data["instances"]
    require(len(instances) == 4, "reflective fixture occurrence count")
    require([data["display_materials"][i["appearance"]]["finish"] for i in instances] ==
            ["mirror", "mirror", "matte", "matte"], "display classification")
    first, second, matte, translucent = [data["appearances"][i["appearance"]] for i in instances]
    close_vec(first, second)
    close_vec(first, matte)
    close_vec(translucent, [.05,.05,.05,.75])
    # Different authored optical reflectivity/slope must have no influence on
    # the exported display style. Compare material metadata only.
    require(data["display_materials"][instances[0]["appearance"]] ==
            data["display_materials"][instances[1]["appearance"]],
            "optical parameters must not alter mirror styling")
    require(any(abs(p[2]) > 1e-3 for p in data["meshes"][instances[1]["mesh"]]["positions"]),
            "curved reflective panel must retain native curvature")
    print("PASS: reflective, matte and translucent display classification; optical parameters not exported")


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def export(exe, scene, output, timeout=40):
    result = subprocess.run([str(exe), str(scene), str(output)], check=False,
                            capture_output=True, text=True, errors="replace", timeout=timeout)
    require(result.returncode == 0, f"export failed ({result.returncode}): {result.stdout}\n{result.stderr}")
    require(output.is_file(), f"missing output: {result.stderr}")
    return json.loads(output.read_text(encoding="utf-8"))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path, required=True)
    parser.add_argument("--shared", type=Path, required=True)
    parser.add_argument("--reflective", type=Path, required=True)
    parser.add_argument("--shadow", type=Path, required=True)
    parser.add_argument("--sync-after", type=Path, required=True)
    parser.add_argument("--cylinder", type=Path, required=True)
    args = parser.parse_args()
    exe = args.exe.resolve()
    with tempfile.TemporaryDirectory(prefix="tonatiuhpp-extraction-") as temp:
        root = Path(temp)
        for scene, oracle in [(args.shared, shared_oracle), (args.cylinder, cylinder_oracle), (args.shadow, shadow_oracle), (args.reflective, reflective_oracle)]:
            scene = scene.resolve()
            before = digest(scene)
            out = root / (scene.stem + ".json")
            first = export(exe, scene, out)
            oracle(first)
            if oracle is shared_oracle:
                second = export(exe, scene, root / "repeat.json")
                require(first == second, "same frozen scene produced different snapshots")
                existing = digest(out)
                result = subprocess.run([str(exe), str(scene), str(out)], timeout=40)
                require(result.returncode != 0 and digest(out) == existing, "output overwrite")
            require(digest(scene) == before, "source scene changed")
            print(f"PASS: {scene.name}", flush=True)
        edited = args.sync_after.resolve()
        checksum = digest(edited)
        after = export(exe, edited, root / "sync-after.json")
        validate_schema(after)
        original = json.loads((root / (args.shadow.stem + ".json")).read_text(encoding="utf-8"))
        old, new = ({i["url"]: i for i in d["instances"]} for d in (original, after))
        require(len(old) == 3 and len(new) == 4 and len(old.keys() & new.keys()) == 2,
                "edited occurrence correspondence")
        h0 = next(i for i in old.values() if "/H0/" in i["url"])
        revised = new[h0["url"]]
        require(revised["id"] != h0["id"] and revised["shape_type"] == h0["shape_type"],
                "H0 ordinal must change, named correspondence survives")
        close_vec(revised["affine"]["origin"], [0,7,5])
        close_vec(after["world"]["sun"]["ray_direction"], [0,math.sqrt(.5),-math.sqrt(.5)])
        close_vec(after["world"]["terrain"]["min"], [-20.2,-20.2,0])
        camera = after["world"]["camera"]
        require(camera["perspective"] is False, "saved orthographic revision")
        close_vec(camera["position"], [2,1,25])
        close_vec([camera["azimuth_deg"], camera["elevation_deg"], camera["angle_deg"], camera["orthographic_height_m"]],
                  [30,-90,55,36])
        require(digest(edited) == checksum, "edited source scene changed")
        print("PASS: edited native scene geometry, occurrence correspondence, Sun and terrain")
        unsupported = root / "terrain-obj.tnhpp"
        authored = args.shadow.read_text(encoding="utf-8")
        unsupported.write_text(authored.replace("min -15.7", 'file "terrain.obj"\n        min -15.7', 1), encoding="utf-8")
        bad = root / "terrain-obj.json"
        result = subprocess.run([str(exe), str(unsupported), str(bad)], capture_output=True,
                                text=True, errors="replace", timeout=40)
        require(result.returncode != 0 and not bad.exists() and
                "File-backed World terrain is unsupported" in result.stderr, "unsupported World terrain")
        empty = root / "empty.tnhpp"
        empty.write_text('#Inventor V2.1 ascii\nTSceneKit { version "2020" }\n', encoding="ascii")
        out = root / "empty.json"
        result = subprocess.run([str(exe), str(empty), str(out)], timeout=40)
        require(result.returncode != 0 and not out.exists(), "empty scene must fail closed")
        print("PASS: empty scene rejected without producing a snapshot")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
