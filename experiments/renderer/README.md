# M3 — renderer-independent visualization architecture (experimental)

## M3.6 local production-deployment candidate

At M3.6 the embedded viewport was opt-in; M3.7.4 below describes
the new automatic startup candidate. Coin3D remains the failure fallback. No graphics SDK or bridge is linked into the scientific kernel or
CLI. Build the existing standalone Filament bridge from the pinned SDK and
the same Qt kit as the application. Then configure the native application with
`TONATIUHPP_ENABLE_EMBEDDED_FILAMENT=ON` and
`TONATIUHPP_FILAMENT_RUNTIME_DIR=<standalone Release build directory>`.
CMake stages only the bridge and five SDK-matched materials to the GUI's
`filament/` subdirectory, including incremental builds. Activate the existing
View > Renderer action without setting an environment variable. An explicit absolute
`TONATIUHPP_FILAMENT_BRIDGE` remains a developer override; missing or
incompatible resources restore Coin and report the error.

The same files are installed to `bin/filament/` on Windows/Linux, and
`tonatiuhpp-gui.app/Contents/MacOS/filament/` on macOS. To install, supply
`TONATIUHPP_FILAMENT_NOTICES_DIR` pointing to a curated flat directory of
reviewed upstream and bundled third-party notices including `LICENSE`.
Do not point at the SDK root. The existing IFW payload path consumes that
install tree; no SDK, standalone viewer or test executables are staged.
Native dependencies, ABI compatibility, licensing completeness and installer
acceptance still require verification. Ubuntu 26.04 LTS is now the approved
Linux release baseline, aligned with the official Filament SDK. Ubuntu 24.04
and other older distributions are not guaranteed for the new release. The release workflow stages Filament in candidate packages using the pinned SDK
and existing installer pipeline. Do not publish the release until the runtime
dependencies, redistribution notices and native installed graphics are verified. Earlier explicit bridge environment-variable instructions remain
valid for development overrides.


Tonatiuh++ has one authoritative scientific scene and optical ray-tracing
kernel. Its display renderer must be replaceable without changing scene
geometry, optical materials, tracker state, physical shading/blocking,
photon intersections, flux, ISPA, scripts or project files. This experiment
does not modify the production application or Coin/SoQt dependency.

## M3.1: value scene snapshot and first native consumer

`SceneSnapshot.h` defines a read-only, owned C++20 value representation:

| Data | Responsibility |
|---|---|
| World geometry | Right-handed metres, +X east, +Y north, +Z up |
| Mesh | Shared local vertex positions, triangle indices and optional unit display normals |
| Affine placement | Double-precision origin and three column basis vectors |
| Instance | Stable occurrence ID, mesh/appearance references, selectability and visual shadow flags |
| Appearance | Display RGBA, never optical material properties |
| Ownership | No Qt, Coin, Filament or scientific-scene pointers |

Snapshot construction rejects invalid indices, colors, non-finite or singular
transforms, invalid resource references and duplicate occurrence IDs.
Read-only access permits the renderer to own its own GPU resources while
retaining no pointers into the scientific scene. IDs need not be sequential
or tied to the array index; only the synthetic field assigns sequential
H identifiers. Real scene extraction must supply the application's stable
occurrence identity and define its lifetime across edits.

The M3.1 producer in `../filament/FieldScene.h` builds exactly the previous
synthetic field and ground with one shared mesh. It owns the snapshot and
grid metadata; the original field is temporary. The Filament viewer maps
world coordinates by (x,y,z) -> (x,z,-y), preserving handedness; it converts
to GPU floats only at the native adapter. Mesh-local coordinates are not
rotated a second time. Selection returns occurrence IDs, not GPU handles.
Spatial batch membership and original submission order are preserved.
The ground is a visual receiver, not a selectable mirror or shadow caster.
The adapter presently supports just the planar fixture, not arbitrary
production meshes, picking of curved geometry, dynamic edits or ray overlays.
Its visual shadow flags do not calculate any scientific quantity.

The renderer-independent CPU test compares the original M2 fixture
against the snapshot/adapter for 1, 7, 1k, 10k, 70k and 100k panels and the
three-panel analytic shadow fixture. It checks all panel transforms and
corners, orientation/handedness, stable ID lookup, data validation,
mesh sharing and topology, display colors and shadow flags, batch order
and representative nearest picks. The original geometry CTest still
checks the analytic shadow projection and 19.68 m² overlap. No GPU or Qt
is necessary for either test. These are geometry/presentation contracts,
not a new physical optical model. M3.1 local Windows tests and visual acceptance passed as reported by
the maintainer. Quantitative performance parity and same-revision native
cross-platform acceptance remain unverified. In particular snapshot construction has new memory
and CPU costs; the existing report timer begins after fixture construction
as before, and cannot measure that added cost. Measure snapshot transfer
and memory separately during integration.

## M3.2: presentation backend and session lifecycle

`RendererBackend.h` has no Qt, Coin or Filament dependency. It defines
typed backend configuration, a physical-pixel viewport, a canonical
perspective camera, a normalized directional light (ray propagation
direction, display intensities only), visual shadow state, selection
by occurrence ID, frame submission outcomes, and typed capability and
configuration reports. The session borrows an immutable snapshot, which
must outlive it. It allows one initialization, defers empty viewports,
rejects invalid camera/light/selection data and fails explicitly instead
of silently changing API or scientific scene. Backend exceptions during
initialization or commands cause shutdown before propagation. Shutdown
is idempotent; this cannot recover from fatal driver errors.

`../filament/FilamentBackend.cpp` owns the native graphics resources and
coordinate conversion. The Qt window creates the adapter for its surface,
owns the fixture and handles GUI input, benchmark timing and CPU picking.
It no longer includes Filament SDK headers. The adapter is still limited
to the existing planar fixture, not a general snapshot mesh consumer.
Capabilities describe the functioning adapter and configured options, not
physical shadow accuracy, effective device MSAA or GPU quality. Lighting
is set at initialization, camera at frame submission. Orthographic
projection, dynamic scene/light updates and production fallback are not
yet implemented.

The third independent CTest checks camera/pick-ray parity with the old
Y-up formulas over multiple fields, angles, zooms and viewports. A fake
backend verifies lifecycle, frame/defer semantics, typed option and light
transfer, stable selection including zero ID, ground rejection, explicit
API mismatch, failure cleanup, and unchanged snapshot flags. It is not
a GPU test. The existing analytic fixture, selection, AA, shadows and
benchmark report v2 remain the native acceptance checks.

M3.2 local acceptance passed: 3 CTests, 19 Python tests, fixture and
70k Vulkan visual checks, and 36 matched OpenGL/Vulkan 4x MSAA benchmark
cases. No systematic local visualization regression was observed versus
M2.3. Same-revision cross-platform and scientific release gates remain.

## M3.3.1: extract real scene snapshots (opt-in)

The `native/` experiment uses the existing production **loader, instance
builder and transform preparation**, not a new parser or optical model.
The console exporter loads a private scene using the normal headless
factory registry. It processes delayed load sensors, builds the canonical
occurrence tree, and runs its existing `updateTree(Transform::Identity)`
on that private tree. It does not update trackers, edit the source file,
trace rays, or export any optical material parameters. The extraction
function consumes the prepared occurrence tree read-only.

Coin's triangle callbacks capture the existing display geometry for
SoQuadMesh and SoIndexedFaceSet backed by SoCoordinate3. Vertices are
object-local, with any display-kit model transform applied once;
the canonical occurrence affine is retained separately in Z-up metres.
Display vertices originate as Coin floats; no claim of increased
scientific precision is made. Mesh indices initially were deduplicated by coincident
positions (M3.3.2 also preserves distinct normals), and repeated instances of one authored shape kit share a
mesh/appearance. Distinct kits are not yet content-deduplicated. Each
instance gets a unique, deterministic **snapshot-local** ID and a
layout-relative child-row path, even if its URL is ambiguous. Neither IDs
nor paths are guaranteed persistent across structural edits.

The initial exporter wrote a new JSON file (`tonatiuhpp.visualization-snapshot.v1`; superseded by v2 below)
containing meshes (positions, flat triangle indices), display RGBA,
instances (string IDs, resource indices, affine origin and column bases),
URL, row path, shape type, reverse-normal flag and visual flags. It is an
experimental interchange format, not a new project file format. An
existing output is refused. It lets Filament consume plain values in a
separate process, avoiding cross-library C++ ABI mixing on Linux.

Supported scope: frozen hierarchy of TSeparatorKit and TShapeKit,
single-color MaterialGL, explicit coordinate-backed display meshes.
Passive TrackerKit occurrences with empty `shape` fields are now
accepted without creating a surface instance or consulting the target
angles. Their saved primary/secondary transforms in the canonical
hierarchy remain authoritative for display. The optional JSON metadata
`tracker_policy: saved_transforms_no_solve` and `tracker_controls` record
control URLs, original row paths and enabled flags. These diagnostic
entries are never renderer instances. The extractor does not call
`updateParents`, `updateTrackers` or tracker armature solvers. TrackerKit
with an imported OBJ display representation is explicitly rejected; it
is not a geometry-free control. Other layout nodes (including arrays),
unsupported primitives, empty meshes or non-finite invalid snapshot
data fail explicitly. Do not treat this as a full production scene exporter:
per-face materials, texture mapping, terrain, overlays,
special visibility and full lighting/material fidelity are not yet
represented; reverseNormals is informational (see M3.3.2 for normals). Shadow/selectability
flags are experimental display defaults, not scientific occlusion
decisions. Saved tracker state is not solved. Coin remains a dependency
of the canonical scene and ray preparation; the presentation boundary
does not remove that dependency from the scientific application.

### Build and test

Enable `TONATIUHPP_ENABLE_RENDERER_EXTRACTION=ON` with BUILD_TESTING in
the existing production build directory and build target
`tonatiuhpp-scene-snapshot`. This is not linked into either production
executable or installed. Run the new CTest `prototype.native_scene_extraction`.
The Python oracle runs the exporter on an authored nested/shared planar
fixture and the existing cylinder benchmark. It checks independent
analytic transforms and mesh geometry, distinct IDs despite duplicate
URLs, shared resources, display color, repeated deterministic extraction,
original source SHA-256, refusal to overwrite and empty-scene rejection.
The maintainer confirmed the initial Windows native test passed
(6.73 seconds).

The additional opt-in CTest `prototype.native_heliostat_field_extraction`
checks two saved heliostat poses with enabled/disabled trackers and
intentionally conflicting target angles. It verifies the original row
paths, shared panel geometry, deterministic results and explicit
rejection of imported tracker display meshes. It then extracts
`examples/benchmarks/benchmark_heliostat_field_v1.tnhpp` and compares
the complete multiset of shape occurrence URLs against the existing
production CLI `list-surfaces` catalog. This includes shapes that are
optically transparent but visually present, e.g. pylons. The oracle
also checks the saved H030 facet origin/basis, its curved mesh, and
its cylindrical pylon transform, and confirms the authored file
SHA-256 is unchanged. The test target builds the existing CLI and the
official MaterialSpecular and SunBuie plugins. This does not certify
physical shadow maps, ray tracing or all possible tracker representations.
The maintainer confirmed both native extraction CTests passed, closing M3.3.1 locally.

## M3.3.2: real scene rendering (opt-in)

The updated exporter adds `normals` to each mesh in the v1 JSON. Normals
come from the original Coin display vertices, are transformed by the
inverse transpose of internal display placement, and normalized. Vertex
sharing respects distinct normals. Re-export earlier snapshots; the new
reader rejects missing normals rather than guessing curved shading.
The native tests now verify normal count, finite unit length, planar
alignment and cylindrical radial alignment, in addition to the earlier
independent geometry and source integrity checks.

The standalone Filament viewer accepts `--snapshot <export.json>`.
The reader checks types, indices, normals, affine matrices, string IDs
and row-path uniqueness; no Coin or scientific data handles cross the
process boundary. Each occurrence gets its own renderable; shared meshes
share GPU buffers. Local tangents encode the original display normals.
World placement is rebased around the bounds for GPU conversion only;
canonical CPU geometry remains in double precision. Camera orbit opens
around those bounds. CPU picking uses the nearest rendered triangle,
ignores zero-opacity surfaces and respects nonselectable occlusion.
Selected occurrence ID and URL are displayed. The original implementation
used an opaque highlight; M3.5 replaces it with a non-destructive outline.
Coin material appearance is approximate, not exact Coin lighting or physical
reflectance. Alpha blending is supported as a display effect; translucent
surfaces do not cast visual shadows in this prototype. Sorting of overlapping transparent
surfaces is not certified. The initial implementation had no ground and fixed light direction;
the World correction below supersedes these limitations. No tracker state or scientific
data can be modified. This is not a full scene renderer (file-backed terrain,
textures, imported tracker meshes, arrays, ray overlays and live
edits remain outside scope).

Four independent C++ tests cover the original fixture, scene contract,
backend lifecycle, and native snapshot bounds/picking including reflected
nonuniform transforms, large offsets, zero IDs and malformed normals.
The full standalone build adds a display-free Qt JSON parser CTest.
Native GPU validation requires the shared fixture (two coincident
occurrences plus a separate one), the cylinder and actual heliostat
field. Validate both native extraction CTests after rebuilding the
exporter. The synthetic benchmark v2 remains isolated; do not compare
one-renderable-per-occurrence native performance with the instanced
synthetic benchmark as if they were equivalent. Initial native automated acceptance passed (two extraction and five
Filament CTests); visual acceptance remains pending as described below.

### M3.3.2 corrective extension: World and material appearance

The maintainer observed missing terrain/shadows and almost-black heliostats
in the real field (3,944 authored occurrences). The native snapshot schema
was extended to **v2** (superseded by v3 below). `world.sun` records the saved
azimuth, elevation, DNI and canonical propagation direction (negative
`SunPosition::getSunVector()`). The renderer uses the saved direction without
solving trackers, converting only at its Y-up adapter. Fixed display lux and
ambient settings are not a physical conversion of DNI; zero DNI or a Sun
at/below the horizon disables direct display light.

`world.terrain` stores the flat GridNode fill/grid flags, bounds, steps
and divisions. Using production GridNode3D's outward snapping and mean Z,
the viewer creates a filled nonselectable display receiver if enabled,
and independent minor/major/axis line overlays if enabled. No manufactured
terrain if fill is off; line grids do not receive shadows. The terrain is
separate from the original occurrence catalog and is not ray-trace geometry.
The camera fits the authored surfaces, not unrelated grid extents.
The grid's tiny depth offset is presentation-only; the ground stays at its
authored Z. External OBJ terrain is explicitly rejected, not substituted
with a plane. Grid sizes are bounded to avoid excessive allocations.

The original snapshot recorded only diffuse color: e.g. H030 has diffuse
(0.05,0.05,0.05), ambient (0.65,0.72,0.79). Export ambient, specular,
emissive and shininess alongside the unmodified RGBA. The original M3.3.2 PBR viewer
used a deliberately approximate 75% ambient + 25% diffuse base color,
retaining alpha. This adapts the legacy Coin appearance without pretending
to reproduce its separate ambient/specular lighting model, or any optical
material. Specular/emissive/shininess are preserved but not yet used by
the original shader. M3.5 supersedes the weighted colour mapping below. The synthetic field continues to use its original tint.
Translucent display materials still do not cast shadows. Visual shadow maps
are not scientific shading/blocking results.

The native shadow fixture `native/world-shadow.tnhpp` has three shared
opaque 6 x 4.28 m panels, Sun azimuth 0/elevation 45, filled grid snapped to
[-16,16] on each axis at Z=0. H0's ground shadow is centered at (0,0,0),
its projected overlap with H1 is 19.68 m² (76.64%), and H2 is unshaded
by the other panels. The native oracle verifies these geometric constants,
saved colors, and failure on unsupported OBJ terrain. The existing field
test also checks the actual saved Sun (180°,67°), ground extents
[-344,344] x [0,360] and H030 ambient and diffuse appearance. A new
toolkit-independent World CTest checks the grid and fill settings, snapped
bounds, Sun direction and legacy color mapping. The full standalone viewer
had six CTests. The maintainer confirmed both native extraction and all six
Filament CTests passed, and the shadows looked correct. The actual field
still lacked a mirror-like finish.

### M3.3.2 corrective extension: reflective display materials

Snapshot **v3** includes an explicit `finish` (matte or mirror) in every
display material. Re-export v1/v2 snapshots. The native exporter marks an
opaque surface whose optical type is exactly MaterialSpecular as a mirror
display candidate; it neither reads the optical reflectivity/slope error
for shading nor modifies scientific data. Other types and translucent
surfaces retain their prior display treatment. The test fixture
`native/reflective-display.tnhpp` covers opaque planar/curved mirrors,
a matte absorber and a translucent specular surface, with shared display
colors. The field oracle also checks the actual mirror and pylon hints.

The independent reflection test checks cubemap face orientation, seams,
roughness levels, finite radiance and finish/opacity rules. There are now
seven standalone CTests. The environment is an illustrative, CPU-generated
sky and ground with no Sun disk, not a reconstruction of actual sky
radiance or reflections of nearby scene objects. See the [viewer
instructions](../filament/README.md) for matte comparison. The production
scientific solver, tracker state and native file formats remain untouched.
The maintainer confirmed two native extraction and all seven Filament
CTests passed, the reflective comparison fixture passed visually and the
actual heliostat field passed visual checks on Vulkan and OpenGL.
M3.3.2 is closed locally; final integration gates remain open.

## M3.3.3.1: snapshot revisions and camera projections

The isolated viewer can reload a complete v3 snapshot on request (L).
The source application remains authoritative: the viewer does not edit
native scenes, solve trackers, change optical properties or trace rays.
Its current snapshot remains owned and immutable until the candidate
parses, validates bounds and camera state, and resolves correspondence.
CPU validation failure leaves the existing scene and selection intact.
After validation, the old engine/swapchain is closed before creating
another for the same window and resolved graphics API. New GPU assembly
uses the new geometry, materials, saved Sun and terrain. A GPU failure
after teardown exits explicitly; there is no GPU rollback claim.

Selection correspondence uses an exact, case-sensitive full URL unique
in both snapshots, matching native shape type, and pickable opacity and
flags. It never uses the previous ordinal or sibling index as persistent
identity. A renamed, removed, ambiguous or nonpickable occurrence clears
selection. Replacing an object with another of identical name/type cannot
be recognized from this contract; durable canonical IDs remain a future
integration requirement. Terrain and tracker controls are never candidates.

P toggles perspective/orthographic in the native viewer. Orthographic
vertical height matches the perspective frustum at its target plane,
with parallel picking rays and an eye kept outside the fitting sphere.
The native viewport uses rounded device-pixel dimensions in picking.
Reload retains orbit, elevation, relative zoom and projection while
reframing around the new authored bounds. It also retains shadow and
mirror-finish controls. The synthetic benchmark remains perspective-only
and retains the original camera and reporting format.

The new independent CTest checks projection framing, parallel rays,
portrait and landscape aspect ratios, clipping, and conservative selection
mapping, including ordinal zero, reorder, removal, duplicates, changed
types and visibility. The native extraction oracle compares the
original world-shadow scene with sync-after.tnhpp: H0's ID and placement
change, H1 is removed, H3/H4 are added and the saved Sun and terrain
change. Source hashes are checked. The complete standalone build has
eight CTests. Maintainer confirmed both native extraction CTests and all eight
Filament CTests passed, and Vulkan/OpenGL fixture and real-field visual
validation passed. M3.3.3.1 is closed locally. See the [interactive
validation instructions](../filament/README.md).

## M3.3.3.2: production camera parity

The v4 snapshot adds `world.camera`: saved TCameraKit position, azimuth
and elevation in degrees, perspective flag, angle and orthographic height
in metres, or explicit null if the native part is absent. The native
exporter reads these fields without constructing a GUI camera. The v3
reader remains supported for orbit viewing, but requires re-export to
obtain native camera metadata. Malformed camera values fail closed.

The neutral `SavedCamera` derives the forward and up basis using the same
Rx(elevation+90), Rz(-azimuth) convention as TPerspectiveCamera. Explicit
up preserves orientation at the poles. The vertical field is unchanged
for landscape views; in portrait, conversion expands the longer
dimension as in production picking. Camera position and direction are
never changed to fit the field. Clipping is derived from conservative
surface bounds including the filled terrain, not saved in TCameraKit;
pixel-identical rendering and clipping are not claimed. A new independent
CTest compares the camera basis and perspective/orthographic pick rays
against separately implemented production rotation formulas, including
portrait windows and poles. The native fixture and field oracles check
the actual authored fields.

C switches between saved-camera (fixed view, click-to-select) and free
orbit. L updates the saved pose and projection when following a saved
camera, and rejects a camera-less candidate before tearing down the old
scene. Orbit settings remain independently available. This is read-only
and one-way; no camera is written into the production scene.

## Next milestones (not implemented)

**End goal:** replace the existing Coin3D visualization scene and its
functionality with a comparable Filament scene inside Tonatiuh++.
Temporary standalone validation is not the final product.

- **M3.3.3.3:** live read-only scene/camera bridge, authoritative revision
  notifications, saved tracker pose updates and stable occurrence identity;
  no independent scientific scene owner or tracker solver in the renderer.
- **M3.3.4:** opt-in embedded renderer integration with Coin fallback;
  interaction, edit notifications, native camera navigation, all supported
  scene geometry/appearance, selection, photon/ray overlays and tool parity.
- **M3.3.5:** scientific, performance and cross-platform acceptance, then
  replace the production visualization path only when parity is established.
  Removing Coin from canonical scene ownership, file loading and scientific
  preparation is a separate subsequent migration, not accomplished by
  switching the renderer.
- **Integration gates:** exact cross-platform compile/test of updated
  sources; actual GPU visual interaction and shadow checks on each OS;
  approved Ubuntu 26.04 release baseline and compatible runtime dependencies;
  matched large-field responsiveness and memory checks; production scientific
  regression and canonical acceptance. No shipping dependency until approved.

The intention is that either Filament or another renderer can consume the
same representation. Filament's active development and Apache-2.0 licensing
are encouraging but not a promise of future maintenance. Keep the contract
backend-neutral, isolate platform integration, pin dependencies, and retain
Coin as the production renderer until the replacement satisfies the gates.

### M3.3.3.3: opt-in live application bridge

M3.3.3.2 was accepted locally on both Windows Vulkan and OpenGL,
including the actual field and comparison with the production Coin viewer.
The live experiment now connects the *running application*, rather than
repeatedly loading saved project files. Configure the normal test build
with `TONATIUHPP_ENABLE_RENDERER_EXTRACTION=ON` and
`TONATIUHPP_ENABLE_LIVE_SNAPSHOT=ON`. The latter option is off by default.
Set `TONATIUHPP_LIVE_SNAPSHOT` to a new JSON filename in a new private
directory before starting the built GUI with a supported scene. The
publisher is deliberately GUI-thread-only; it observes layout, terrain and
Sun notifications, reads the authoritative camera values, and uses the
same temporary instance tree and display extraction as the CLI. It does
not call the tracker solver or write the project. During modal dialogs
and guarded GUI tracing/analysis it defers publication. After opening or
editing a scene, the latest complete state is committed with QSaveFile.
Camera-only changes reuse the last extracted display snapshot. The
publication includes an opaque document token (not a durable occurrence ID).
If unsupported geometry or invalid data is encountered, a separate error
record replaces the JSON; no partial scene is represented as valid.

Launch the standalone viewer with `--snapshot PATH --follow --camera saved`.
It polls the file and a SHA-256 digest; the complete candidate is validated
before any resources are retired. If non-camera data is identical, the
existing renderer and picking scene are retained. For all other revisions
selection is cleared rather than guessing identity; full resources are
recreated. Invalid data keeps the last valid view with LIVE STALE status.
Use C to inspect independent orbit or return to the saved/native camera.
The file is a disposable local transport, not a document or scientific
data export. Close both processes and remove the private directory when
finished. A stopped producer leaves its final snapshot; no heartbeat is
implemented. Partial-scene fallback, persistent identities, incremental
geometry updates, bidirectional controls and embedded presentation remain
future work. No production installer or default build enables this bridge.

The display-free `prototype.native_live_snapshot_publication` CTest
uses the actual publisher and native loaded fixture to check camera-only
changes, terrain/transform notifications, suspended publication,
rejection/recovery and document replacement without modifying the input.
Native visual acceptance requires the running GUI on the actual field,
including unsaved edits, tracker updates produced by the existing GUI,
camera moves/projection switching and opening another document. Confirm
that scientific regression tests and source document hashes remain intact.


### M3.3.4.1: optional embedded viewport

Build with `TONATIUHPP_ENABLE_RENDERER_EXTRACTION=ON` and
`TONATIUHPP_ENABLE_EMBEDDED_FILAMENT=ON`. Set `BUILD_TESTING=ON` only if building independent tests. Separately build the Filament
prototype with `TONATIUHPP_FILAMENT_EMBEDDED_MODULE=ON`. Set the absolute
path to the resulting bridge library in `TONATIUHPP_FILAMENT_BRIDGE` and
optionally set `TONATIUHPP_FILAMENT_BACKEND` (`auto`, `vulkan`, `opengl`,
`metal`) before starting the developer GUI. The SDK-matched `.filamat` files
must be adjacent to the bridge library and Qt runtime must be available.
Use **View > Filament viewport (experimental)** to switch the same primary
view between Coin and Filament. The scene tree and property editor remain
the original ones. Click a rendered surface to select; Ctrl+click toggles;
click empty space to clear. Tree selection of a parent highlights its
visible descendants. Left drag orbits, Ctrl+drag rotates in place,
Shift+drag pans, wheel zooms, P toggles projection. Camera parameters use
the same native World camera fields; no changes to scientific variables.

The embedded renderer uses the same validated snapshot export/parser in
memory through a versioned C interface, not the live file follower. Row
paths are revision-scoped and validated against persistent Qt model indices,
not names or URL uniqueness. A stale revision cannot be picked. Full
geometry/World revisions rebuild the renderer; camera changes do not.
Unsupported data and recoverable renderer errors return to Coin, and ray
presentation restored Coin in M3.3.4.1; superseded by M3.3.4.2 below.
Fatal driver errors are not recoverable by this mechanism.
The existing scientific model, file formats, tracker solve, scripts and
normal Coin default are retained. The test target `prototype.native_embedded_occurrence_mapping`
checks occurrence paths, ancestor selection and stale index invalidation.
Native integration, OS-specific child surface handling, Linux xcb, macOS
Metal, remaining viewer commands, overlays, scene coverage and performance
require validation before any production rollout.


### M3.3.4.2: ray and photon presentation

Rebuild both the GUI and bridge together (C ABI v2; a v1 bridge is rejected).
The embedded viewer now renders existing GUI ray results without switching to
Coin3D. The original DrawRays routine is unchanged: read-only extraction of
its generated Coin display graph preserves the exact sampled coordinates,
ray partitions, existing screen-ray cap, and actual Rays/Photons switches.
No synthetic paths, re-tracing, export changes or photon-buffer reads are
introduced. Use **View > Rays** and **View > Photons** to toggle the same
original visibility actions as the Coin context menu. Run tracing in the
normal GUI, with retained photons and no surface-filtered export, before
comparing both viewports. Switching renderers retains the existing graph.
Existing script interception display uses that same graph. A new trace
replaces the graph, and existing clear/document replacement semantics apply.
The scientific pause guard prevents partial graph capture during tracing.
The GPU overlay uses independent line segments (no cross-ray connections)
and one point per recorded display sample; it is unlit, depth-tested,
non-pickable, does not cast/receive shadows and does not change scientific
coordinates. Native point rasterization is backend-dependent, not a claim
of Coin's exact 3-pixel markers. Only overlay GPU resources are replaced
if display geometry changes. Visibility-only updates reuse them. The
clipping interval includes visible overlay bounds; the camera pose and
zoom remain unchanged. The existing display-free extraction CTest
`prototype.native_ray_overlay_extraction` exercises DrawRays itself with
known photons; the independent `prototype.native_ray_overlay_contract`
checks partition and clipping invariants. Native rendering and scientific
regression remain acceptance gates.

### M3.4: native viewport functional parity candidate

Rebuild the GUI and the bridge together. ABI v3 adds the display mode and
navigation indicator state; mismatched older modules are rejected. The
new `hud.filamat` must accompany the existing four SDK-matched materials.
The native scene tree, file format, camera properties and ray display
actions are shared with Coin. Right-click inside the Filament viewport to
open the existing Camera, Show and Rendering menus. Default uses the
original native command; Selected aims the authoritative saved camera at
the original native selection target (coincident target falls back to All).
All frames the authored surface bounds in the actual viewport, with terrain
as the fallback for an empty document. All is a recovery command: after a
horizontal or upward view it adopts a downward elevation, preserving
azimuth and projection. East/North/Zenith and Sun to/from use native
angles; a scene-facing direction that would exclude the entire authored
bounds automatically frames those bounds. A valid anchored command keeps
the center hit (or world Z=0 intersection); without an anchor it fits the
scene in the requested direction. Zenith and Sun (to) deliberately look
up, and may show only sky; exact horizontal/underneath views can also be
edge-on or terrain-occluded. The status bar identifies upward views.
Camera commands use current saved camera data and validated bounds rather
than requiring a freshly submitted frame. Coin behavior is unchanged.
The original Ctrl shortcuts and Ctrl+Tab draw-mode cycle are retained.
Plain left drag retains the previously accepted orbit gesture; Alt drag
orbits as in Coin, Ctrl drag rotates, Shift drag pans. In perspective,
Alt+Shift and Ctrl+Shift preserve an off-center picked point/ray when the
constraint is solvable. Wheel zooms at cursor; Ctrl-wheel at center;
Shift-wheel recenters in perspective. P switches projection. Orthographic
zoom preserves the cursor point. A small red/east, green/north, blue/up
orientation indicator and modifier-active aim brackets are display-only.
The Sun disk is drawn by the Filament skybox using a visual SUN light;
its direction follows the saved Sun, and its visual angular radius is
0.265 degrees. This does not substitute for Tonatiuh++'s scientific sunshape.

Rendering modes share the native action group: Material, Mesh, Material +
Mesh. GPU line indices come from the already extracted triangle mesh, with
shared index pairs deduplicated. A triangulation diagonal can be visible
which is not shown on a Coin quad. Wire geometry is allocated lazily and
reused while switching modes; selected occurrences keep their highlight.
The world grid/fill and ray/photons do not change with the plant draw mode.
Wireframe still selects using the triangle surface, not line pixel hits.
In mesh-only mode plant filled geometry and its visual shadows are removed.
None of these operations change the optical model.

An intentionally empty editor is supported (including grid-only or no
terrain fill); the standalone extractor and file follower retain their
strict empty-scene rejection. Add/remove the last shape without switching
back to Coin. Unsupported imported tracker OBJ meshes, file-backed terrain
and unsupported layout primitives still explicitly restore Coin rather than
silently omit geometry. Native geometry coverage, appearance differences,
right-Shift-specific Coin gestures and any backend-dependent HUD/line
rasterization limitations must be assessed before declaring full production
parity. This is a functional candidate, not an accepted default renderer.

Validation: run the existing native regression suite and the 13 Filament
CTests (11 independent + two Qt-dependent in the embedded-module build).
`prototype.native_viewport_parity` covers CPU mesh topology, pick depth,
framing at both aspect orientations/projections, anchored navigation,
empty-scene bounds, screen-plane indicators and style ABI validation.
Existing native publication and Qt snapshot-file tests also exercise
explicit empty-editor extraction and parsing. Run the following in the
same GUI session for the analytical world-shadow fixture and the actual
heliostat-field project on Vulkan and OpenGL:
- right-click menus, camera default/selected/all, all cardinal and Sun
  views including anchored variants, shortcuts, projection and portrait
  resize; compare commands and camera fields with Coin;
- orbit/rotate/pan, anchored modifiers, cursor and center wheel zoom,
  orientation arrows, aim brackets, Sun visibility looking toward Sun;
- all three draw modes, selected/parent/multiple highlights, terrain and
  ray/photons visibility, switching back to Coin and back to Filament;
- new empty document, toggling grid/fill, inserting and deleting the last
  shape, and opening another project; no stale picks or unexpected fallback.
- verify saved camera and ordinary scene editing, and unchanged scientific
  regression. Check unsupported scenes restore Coin with a diagnostic.

### M3.5: revision lifetime and compatibility

The v4 in-process bridge owns a snapshot until replacement succeeds.
`SceneRevision.h` defines the conservative reuse contract: exact shared mesh
values and occurrence/resource slots, unchanged visibility/shadow/finish
classes, terrain and visual illumination. Compatible transforms and tint
updates reuse GPU geometry and material instances. A bounded display-origin
shift prevents distant revisions from losing local float precision. Other
revisions retire scene-owned resources while preserving the native rendering
context. A failure closes the renderer session and the host retains Coin.
The entire canonical presentation is still captured and transferred per
non-camera revision; no mutation or physics changes occur in the scientific
kernel. M3.7.1 below implements native instancing; native performance and cross-platform evidence remain pending.

### M3.5 material editing and non-destructive selection

The native display adapter uses independent diffuse RGBA and ambient RGB
parameters for initial construction and compatible revisions. Matte diffuse
passes through unchanged; mirror diffuse is mapped to a metallic base in
[0.65, 1] per channel, preserving an illustrative reflection floor. Legacy
ambient is a bounded visual fill (0.22 times authored RGB) implemented using
the shader's exposure-independent emissive channel, not physical emission.
Transparency is retained; the transparent shader attenuates the fill with
opacity. Specular, emissive and shininess remain metadata, not fully
reproduced legacy lighting controls. This is not a match to Coin's exact
lighting equation or measured solar reflectance; no changes to optical
parameters, scientific output, saved files or extraction schema.

Native selection renders yellow, depth-tested padded local bounding-box
edges from a single shared unit-box mesh and reusable instance-table pool.
Material, mesh and combined modes preserve their own materials, and
selection contributes neither shadows nor pickable/scientific geometry.
The box follows canonical occurrence transforms and is refreshed across
revisions; deselection hides the outline. Invisible geometry does not acquire an opaque highlight. Shader packages must be rebuilt from
the same pinned SDK. Native visual and performance validation remain open.


### M3.7.1 — native large-field batching and preparation

Native extraction interns display meshes and appearances with exact value
comparison (including normals, triangle order, color, finish and legacy
material channels); hashing is only a lookup accelerator. Occurrence IDs,
row mappings, transforms and all scientific objects remain independent.
Re-export old JSON snapshots to benefit from the shared resource indices.

Opaque positive-handed surfaces with identical display resources and
selection/shadow flags are explicitly instanced within 128 m spatial
cells, respecting the device-reported maximum table size. Transparent
surfaces retain per-occurrence blending order; mirrored-coordinate
transforms remain singleton to preserve winding policy. Invisible surfaces
stay in the snapshot but are not submitted. Solid/wire batches share the
same transforms; local mesh bounds are conservatively transformed to
rebased Y-up bounds. Selection uses independently pooled outline tables.
Compatible placement changes update the relevant tables and bounds; a
handedness or structural change rebuilds scene resources. A capacity
guard prevents predictable entity exhaustion rather than omitting geometry.
Explicit batching is independent of the optional SDK automatic-instancing
switch. The normal scene log reports occurrence, visible, draw-batch and
resource counts.

For the embedded viewport, capture and path mapping remain on the GUI
thread; one worker serializes, validates and prepares immutable host-side
snapshot values and bounds. It never uses live Coin objects, GUI objects,
or Filament handles. Edits and viewport changes invalidate outstanding
results. Final bridge-side parse and GPU upload remain synchronous; actual
70,004-heliostat responsiveness must be measured locally. The previous
synthetic benchmark does not establish that the real model loads or
that the initial import is nonblocking.

Rebuild the configured bridge runtime and native application together;
the ABI and material package formats are unchanged. Run the existing
scene revision and native extraction tests, then open the actual Christmas
model in the embedded viewport, check orbit/zoom, mirror colors, shadows,
selection and combined wire/material mode. Switch back to Coin if an
unsupported scene reports a capacity error. Native GPU validation, full
scientific regression and cross-platform acceptance remain required before
changing the default renderer.


### M3.7.2 — Sun-aligned reflections and atmospheric visualization

The native viewer uses the saved Sun's **opposite propagation vector** in
Filament Y-up coordinates to generate a deterministic clear-sky reflection
environment, including zenith/horizon variation, warm forward scattering
and a smooth twilight transition. The 128x128 cubemap supplies specular
reflections with five GGX mip levels; CPU texels are reused across structural
edits at unchanged Sun direction. The SUN light remains the sole direct
light and shadow source. No solar disk is baked into the reflection cube.
The visible background is now rendered separately (M3.7.3 below).

The embedded View menu has separate **Daylight sky** (background visibility)
and **Atmospheric haze** (aerial perspective) controls, both initially enabled.
Hiding the sky does not remove its reflections, and disabling haze leaves
the underlying scene and its lighting unchanged. Haze uses the SDK's
distance-dependent global fog, a constant extinction factor of 0.000035
per metre (about 3.4% extinction over 1 km before in-scattering), a 40%
opacity cap and a cutoff. It is an illustrative, uncalibrated visual
scattering approximation, not the physical absorption or transmission
model in World > Air. Neither control alters saved projects, material
optics, ray tracing, DNI or computed power. The controls are disabled when
using Coin3D; current choices survive viewport switching, not application
restart.

The bridge ABI is **v5** (entry point `tpp_filament_bridge_v5`); the snapshot
JSON v4 is unchanged.

### M3.7.3 — geographic direction indicators and angular sky

The visible sky has a bounded, Sun-dependent cool display palette:
atmospheric blue zenith (#457DB8), glacier blue horizon (#B7D4EB),
steel blue below the horizon (#536C88) grading into midnight blue
(#192B42), and a smooth twilight/night transition. These are nominal RGB
targets, not calibrated radiance or guaranteed monitor colours. Dark navy
compass ink by day and ice-blue ink at night complement the palette;
native selection outlines use solar gold (#FFCD55). This styling does
not override authored terrain, heliostat or receiver colours, nor the
reflection IBL. The built-in World > Terrain display fill is styled
separately in matte slate blue, and its minor, major and axis lines use
ice-blue tints with increasing opacity. The fill retains ordinary lighting
and shadow reception; grid geometry, spacing, visibility and scientific
scene data are unchanged. The angular solar disk is drawn at the saved
Sun direction and approximately 0.265-degree radius when direct light is
present. Unlike the IBL, the display background uses the explicit
canonical +Z-up angular rays shared with the horizon compass, including in
orthographic plant views. The clear boundary is zero elevation; it need
not coincide with the edge of a finite terrain model. The display sky is
not an optical surface, emission model or calibrated spectral sky.

North +Y (0 degrees), east +X (90), south -Y (180), west -X (270).
Compass ticks are anchored to exact zero-elevation azimuths. Tick lengths
and solid single-colour vector labels are specified in pixels, avoiding
oversized graduations with a narrow lens and font/platform dependencies.
The secondary ring is offset by three pixels, and cardinal/intercardinal
labels are prioritized when space is limited. The background and compass
reuse the updated `hud.filamat` (fog variant filtered) in two depth-tested,
non-depth-writing draws. They cannot cast or receive shadows, affect
picking, or contribute to scene extent. Opaque geometry occludes them;
transparent scene draws follow them. Haze still affects terrain and
mirrors, not these two angular draws. Daylight sky toggles them together.

Rebuild and stage the bridge and new `hud.filamat` together (same five
package filenames, ABI v5 unchanged). The existing viewport contract checks
the geographic directions, shared sky-ray map, roll, narrow lenses,
constant tick lengths, clipping and orthographic parity. Native GPU
validation must compare the horizon, indicator contrast, haze toggle,
reflection/shadow stability and both projection modes. No changes were
made to the reflection IBL algorithm or the scientific kernel.

## M3.7.4 — default viewport candidate

With the embedded runtime configured, a fresh preference automatically attempts
Filament on the supported native Qt platforms (Windows, macOS Cocoa, Linux xcb).
Otherwise the GUI keeps Coin3D. The existing runtime, material and ABI checks
remain in force. A recoverable activation or rendering error restores Coin3D
and reports the reason. A process-fatal driver error cannot be recovered in
process.

Use **View > Renderer > Filament** or **Coin3D (compatibility)**. With no
session override, the chosen renderer is remembered (Filament only after a
frame is submitted successfully). The startup setting is independent of the
document, optical properties and scientific ray tracer.

The optional environment variable `TONATIUHPP_VIEWPORT=auto|filament|coin`
overrides the saved selection for that session without modifying it. Use
`coin` for recovery after a native crash. Explicit Filament selection reports
missing or incompatible runtime resources. Automatic selection silently keeps
Coin if no native bridge exists or the windowing platform is unsupported.
Existing `TONATIUHPP_FILAMENT_BACKEND` and `TONATIUHPP_FILAMENT_BRIDGE`
overrides still work. Linux Wayland is not yet a supported native Filament
surface; macOS Metal and Linux xcb require native acceptance before release.

The existing Coin/SoQt-specific GUI regression driver uses the public Coin
override, so its native picking checks remain meaningful. Validate Filament
startup, renderer switching, large-field rendering and fallback separately in
the actual application. No changes to the scientific kernel or package ABI.
