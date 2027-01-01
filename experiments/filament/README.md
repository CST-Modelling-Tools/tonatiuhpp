# M2 — isolated Google Filament prototype

**Experimental only.** This project is not part of the production build and
does not link Coin, SoQt or the Tonatiuh++ scientific kernel. It does not read
or modify project files, physical optical materials, photons, flux, ISPA or the
immutable scientific references. It renders a deterministic synthetic planar
field with the M1 dimensions (6 × 4.28 m panels, 8 m spacing, 2 m centre height,
10–30 degree tilt). The renderer uses Y-up coordinates equivalent to the
Coin fixture's Z-up coordinates. The display materials are illustrative.

## Dependencies and build

Use the matching [Filament v1.82.0 desktop SDK](https://github.com/google/filament/releases/tag/v1.82.0)
and the matching bundled material compiler. See the [pinned SDK linking
instructions](https://github.com/google/filament/blob/v1.82.0/filament/README.md).
Keep the SDK and build outside the source-controlled experiment. Record the
downloaded archive SHA-256 and provenance. Do not copy SDK binaries into the
production installer or change the project's third-party dependency revisions.
Review Apache-2.0 and third-party notices before future redistribution.

Windows: Developer PowerShell for the MSVC x64 compiler matching the Qt kit;
extract the official Windows SDK and set `$sdk` to its root containing
`include/filament/Engine.h`, `bin/matc.exe` and `lib/x86_64/md`.

```powershell
$qt = "C:/Qt/6.10.1/msvc2022_64"
$env:PATH = "$qt/bin;$env:PATH"
cmake -S experiments/filament -B build-filament -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=$qt" "-DFILAMENT_SDK=$sdk"
cmake --build build-filament --parallel 4
ctest --test-dir build-filament --output-on-failure
python experiments/filament/test_benchmark.py -v
```

Use a single-config Release build. On macOS use the matching single-architecture
SDK and Qt kit; Metal is the intended native backend. On Linux use the
matching Clang/libc++ SDK built on a compatible Linux baseline (see below)
and Qt xcb window (X11 or XWayland); direct Wayland
integration is not implemented. Windows uses OpenGL or Vulkan, not D3D11.
The default backend is resolved by Filament; explicit options are
`--backend opengl`, `--backend vulkan`, `--backend metal` as supported on the
particular device. A resolved backend name does not prove hardware acceleration.
Record OS, GPU and driver separately. All native configurations remain to be
validated. The geometry test can be built independently of Qt and Filament
with `-DTONATIUHPP_FILAMENT_GEOMETRY_ONLY=ON`.

## Visual gate — before measuring large fields

```powershell
.\build-filament\tonatiuhpp-filament.exe --fixture shadow --shadows on --backend opengl
```

Three real planar panels with horizontal faces, sunlight travelling along
(0,-1,+1). The high panel H0 is at (0,4,-4); H1 is at (0,2,-1); H2 is
at (10,2,-2), in metres. The projected H0 ground footprint is centred at
(0,0,0), 6 × 4.28 m. H0 shades 19.68 m² (76.64%) of H1's 25.68 m²
surface; H2 is unshaded by the other panels. The ground receives shadows;
all panels cast and receive shadows. The footprint is the projection of
H0 alone, not necessarily a distinct patch where other shadows overlap.
The independent geometry test confirms this analytic reference, **not the
GPU shadow output**.

Drag to orbit, wheel to zoom, click a panel to select its stable H-index
and highlight it. Press S to toggle visual shadows without modifying geometry,
R to reset the camera. Verify that only illumination changes with S, and
that shaded areas stay attached to the appropriate world-space surfaces as
the camera orbits. Check for false self-shadowing, missing ground shadows,
cascade seams and flicker. Report screenshots with shadows enabled and
disabled, and the resolved backend console message. If this gate fails,
stop and diagnose before benchmarking.

Next use `--count 1000`, then `--count 70000` and repeat the same checks.
Default: PCF, four 2048-pixel cascades, stable shadows on. Experimental
switches: `--map-size 1024|2048|4096`, `--cascades 1|2|3|4`,
`--stable on|off`. Change one variable at a time; do not disable shadow
reception on mirrors to mask artifacts.

## M2.1 — visual antialiasing experiment

Initial M2 Windows Release build, geometry CTest, three Python tests and
analytic-fixture visual check passed on the maintainer's laptop. The
70k OpenGL field looked much better than the Qt Quick 3D experiment and
felt much more responsive. Large-field moiré remained with shadows off.
That supports a geometric-aliasing diagnosis but does not exclude other
shadow artifacts. Quantitative performance and portability remain open.

Select a single mode at process startup (kept fixed throughout a run):

| Flag | MSAA requested | Post-processing | FXAA | TAA |
|---|---:|---|---|---|
| `--aa none` (default, M2 baseline) | 1 | off | off | off |
| `--aa msaa4` | 4 | off | off | off |
| `--aa msaa8` | 8 | off | off | off |
| `--aa post` | 1 | on | off | off |
| `--aa fxaa` | 1 | on | on | off |
| `--aa taa` | 1 | on | off | on |

The pinned Filament v1.82.0 renderer supports MSAA through an intermediate
buffer even with post-processing disabled. FXAA and TAA require
post-processing, which may change the tone/color and cost of rendering.
Compare those modes against `post` as well as the original baseline.
Post-processing dithering is disabled for these comparisons. TAA uses native
resolution (no upscaling). The SDK's configuration getters are checked;
a mismatch fails rather than silently accepting a different configured mode.
The actual MSAA hardware sample count may be lower than requested; the
report deliberately labels it *configured*, not effective. No hardware
or OS-specific AA code, no geometry simplification, and no scientific changes.

Visual comparison (close each window before opening the next):

```powershell
foreach ($aa in @("none","msaa4","msaa8","post","fxaa","taa")) {
    Write-Host "AA mode: $aa"
    .\build-filament\tonatiuhpp-filament.exe --count 70000 --shadows on --backend opengl --aa $aa
    if ($LASTEXITCODE -ne 0) { throw "AA mode failed: $aa" }
}
```

Use the same window dimensions, display scaling and camera view. Start
from the reset position (R), inspect distant patterns, use the same wheel
steps and approximate orbit, and toggle S at rest. In TAA mode let several
dozen frames settle and then orbit to inspect moving-image ghosting, residual
shimmer, softness and identification of a selected heliostat. Repeat the
three-panel analytic fixture in the preferred mode and confirm the same
mutual/ground shadow relationships. Save screenshots labelled by mode,
shadow state and backend, and record subjective responsiveness; this is
not an automated pixel-exact comparison. Report unsupported modes rather
than replacing them silently. Keep the original `none` default until the
visual and quantitative portability gates pass.

## M2.2 — matched AA performance and memory

M2.1 Windows visual observations (Intel UHD Graphics/OpenGL, 70k):
MSAA 4x and 8x were both acceptable, with little noticeable difference.
Post-only and FXAA generated black screens; the cause is unconfirmed.
TAA generated temporal noise at long distances, but worked well where
individual panels were clearly distinguishable. Use only none, MSAA 4x
and MSAA 8x in the matched benchmark. The provisional preference is
MSAA 4x; the application default stays unchanged until acceptance.

No viewer rebuild is necessary after applying the M2.2 patch to a built M2.1
prototype. Install the optional pinned process sampler in the existing
Python environment (not a production dependency):

```powershell
python -m pip install -r experiments/filament/requirements-benchmark.txt
python experiments/filament/test_benchmark.py -v
python experiments/filament/test_benchmark_matrix.py -v
```

Smoke (six cases, one repeat):

```powershell
$m22Root = Join-Path $HOME ("TonatiuhPP-Filament-M22-" + (Get-Date -Format yyyyMMdd-HHmmss))
python experiments/filament/benchmark_matrix.py --exe build-filament/tonatiuhpp-filament.exe --output "$m22Root/smoke" --backend opengl --counts 1000 --repeats 1 --frames 15 --warmup 10
```

After a successful smoke, run the full 54-case matrix:

```powershell
python experiments/filament/benchmark_matrix.py --exe build-filament/tonatiuhpp-filament.exe --output "$m22Root/scaling" --backend opengl
Import-Csv "$m22Root/scaling/comparison.csv" | Format-Table mirror_count,shadows,aa_mode,median_frame_ms,median_p95_frame_ms,paired_median_frame_change_pct,median_peak_sampled_rss_mib,median_peak_sampled_private_mib -AutoSize
```

Keep the machine on AC power, use an unchanged display and scaling, close
competing graphics workloads, and do not interact with the benchmark windows.
The run plan rotates AA order and alternates the shadow order; it reduces,
but does not eliminate, thermal and other time-varying effects. The three
repeats per group have matched baseline and candidate measurements; the
median of the paired percentage frame-interval changes is the descriptive
decision metric, with min/max effects shown. No formal performance PASS or
statistical confidence interval is assigned. Repeat unstable runs rather
than hiding variability. Keep separate directories for different backends,
machines or driver versions. Record GPU and driver separately; the backend
name alone does not establish hardware acceleration.

The harness retains a manifest (platform, configuration, executable and
material hashes), each JSON timing report, console log and memory CSV,
per-run summary, paired comparison, and a completion marker only after
the full matrix passes configuration validation. It stops on the first
failure; failed/partial runs are not comparable to completed matrices.
RSS is sampled approximately every 100 ms over the viewer lifetime,
including construction and shutdown. Windows private bytes are captured
when exposed by psutil; otherwise the column is blank. These are sampled
process metrics, not exact peaks, GPU memory, or a portable measure of
total graphics allocation. Compare memory within the same OS. Sampling
and process monitoring add some overhead; keep the interval identical.
The matrix adds no scientific or rendering changes and cannot establish
scientific correctness, production speedup, or actual hardware MSAA
sample count. Final production acceptance still requires full scientific
regressions and exact frozen-reference comparison before integration.

## M2.2 closeout and M2.3 — native backend validation

Local Windows OpenGL matrix (Intel UHD Graphics) completed all 54 cases.
With shadows enabled, median submission intervals (none/4x/8x) were
6.969/7.252/25.736 ms at 10k, 15.229/15.912/39.889 ms at 70k, and
16.751/18.035/43.552 ms at 100k. Paired 4x effects were +4.06%, +3.64%
and +7.81%, with about 50 MiB extra sampled peak RSS. The 8x mode was
much more costly with no appreciable visual improvement on this device.
The maintainer accepted proceeding with 4x as preferred, 8x as optional,
and none as compatibility fallback. These are local descriptive results,
not a formal stability, GPU frame time or production speedup verdict.

The backend smoke harness uses the existing M2.1 viewer and the M2.2
optional psutil dependency. No rebuild is needed if the M2.1 viewer is
already built. It runs one process per case and verifies the actual
resolved backend, instance counts, CPU reference pick, viewport, shadow
and AA configuration. It retains failures, continues independent cases,
and returns nonzero if any case fails. A configuration PASS cannot
detect black screens, device software fallback or incorrect shadows.
The completion marker explicitly records visual status NOT_ASSESSED.

Windows (existing Developer PowerShell, Qt kit on PATH):

```powershell
python experiments/filament/test_validate_backends.py -v
$m23Root = Join-Path $HOME ("TonatiuhPP-Filament-M23-" + (Get-Date -Format yyyyMMdd-HHmmss))
python experiments/filament/validate_backends.py --exe build-filament/tonatiuhpp-filament.exe --output "$m23Root/smoke" --backends auto opengl vulkan --counts 1000
Import-Csv "$m23Root/smoke/backend-validation.csv" | Format-Table requested_backend,resolved_backend,aa_mode,shadows,configuration_status -AutoSize
```

Record GPU and driver separately (e.g. `Get-CimInstance Win32_VideoController
| Select-Object Name,DriverVersion` on Windows). If a backend fails,
inspect that case's console log; do not silently substitute another API
or modify system drivers. Unsupported hardware is a recorded coverage
limitation, not a PASS. After smoke, validate 70k separately with
`--counts 70000` and a new output directory; do not compare smoke timing
as a controlled benchmark. For native visual validation launch each
supported explicit backend with `--fixture shadow --aa msaa4 --shadows on`
and then `--count 70000 --aa msaa4 --shadows on`. Also check `--aa none`
as the compatibility baseline. Toggle S and orbit/zoom, click a panel
and verify stable identity, inspect projected ground shadows and mutual
shade, incorrect self-shadowing, black frames, moiré and responsiveness.
Capture screenshots and console logs per backend; this manual gate is
mandatory even when the automated configuration checks pass.

Linux: extract the official v1.82.0 Linux SDK (x64 or ARM matching the
Qt kit). Set FILAMENT_SDK and QT_PREFIX to absolute paths. Install matching
Clang/libc++ development tools plus Qt Core/Gui, Ninja and CMake >= 3.28.
Use a real desktop session with X11 or XWayland (Qt xcb).
```bash
export QT_QPA_PLATFORM=xcb
CC=clang CXX=clang++ cmake -S experiments/filament -B build-filament -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=$QT_PREFIX" "-DFILAMENT_SDK=$FILAMENT_SDK"
cmake --build build-filament --parallel 4
ctest --test-dir build-filament --output-on-failure
python -m pip install -r experiments/filament/requirements-benchmark.txt
python experiments/filament/test_validate_backends.py -v
python experiments/filament/validate_backends.py --exe build-filament/tonatiuhpp-filament --output "$HOME/filament-m23-linux-smoke" --backends auto opengl vulkan --counts 1000
```

macOS: extract the official v1.82.0 macOS SDK, use matching single-architecture
Qt kit and Apple Clang. Set FILAMENT_SDK and QT_PREFIX similarly.
```bash
cmake -S experiments/filament -B build-filament -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=$QT_PREFIX" "-DFILAMENT_SDK=$FILAMENT_SDK" "-DCMAKE_OSX_ARCHITECTURES=$(uname -m)"
cmake --build build-filament --parallel 4
ctest --test-dir build-filament --output-on-failure
python -m pip install -r experiments/filament/requirements-benchmark.txt
python experiments/filament/test_validate_backends.py -v
python experiments/filament/validate_backends.py --exe build-filament/tonatiuhpp-filament --output "$HOME/filament-m23-macos-smoke" --backends auto metal --counts 1000
```

Both non-Windows commands are intended native configurations, not verified
build results. Use the SDK library folder override if the extracted
architecture-specific packaging differs. Direct Wayland is not implemented.
No cloud/virtual/software-only CI run can substitute for the native visual
gate. Before integration retain the Coin/SoQt production implementation,
review native SDK linking/licensing and complete the unchanged full
scientific regression and exact acceptance benchmark.

## M2.3 — Windows closeout and opt-in hosted compile gate

The maintainer passed all 12 Windows 1k backend configuration cases
(auto resolved Vulkan) and Vulkan native visual validation. The 36-case
OpenGL/Vulkan 4x benchmark showed OpenGL preferable for small fields on
the Intel laptop, with competitive performance at 70k/100k when shadows
were enabled. These are submission intervals, not GPU timings, and no
universal backend preference is justified.

The separate `Filament prototype CI` workflow builds the actual prototype
against Qt 6.10.1 (originally 6.6.3) and the official Filament v1.82.0 desktop SDK on Windows
2022 x64, Ubuntu 26.04 x64 (Clang/libc++ 21) and macOS 15 arm64.
All platforms verify the published SDK asset SHA-256 and size. Windows
also pins the maintainer's accepted archive hash; Linux pins the archive
verified in the initial run
(`3812b82ed832a151c4011e3d18c5368e1572633a745fee1e06caea3ff08e1230`).

Initial [run #52013069843](https://github.com/CST-Modelling-Tools/tonatiuhpp/actions/runs/52013069843)
passed on Windows and macOS. On Ubuntu 24.04, the official SDK's matc
required GLIBC_2.43 and could not start. The corrective
[run #52014594688](https://github.com/CST-Modelling-Tools/tonatiuhpp/actions/runs/52014594688)
successfully built Filament from its pinned source revision on Ubuntu 24.04,
compiled the material and C++ sources, then failed at final linking: the
libc++ instantiation of the Qt QJsonObject initializer-list constructor
could not resolve against the libstdc++ Qt binary. The report now uses
Qt's native insert API, preserving all field names and values. This
corrects the observed ABI boundary; it does not certify every possible
future mixed-standard-library interface.

With Qt 6.10.1, the integrated CI exposed a second mixed-library issue:
QTimer::singleShot passes a std::chrono duration to the Qt binary.
The standalone viewer uses a scoped QTimer with setSingleShot(true) and
the integer start(milliseconds) API instead, retaining the same ten-minute
benchmark deadline without changing the renderer, trace or report contract.
Linux validation of this correction remains pending.

To avoid recompiling Filament for routine CI, the experimental Linux job
now targets Ubuntu 26.04 LTS (glibc 2.43). It uses the official SDK and
records the OS, compiler, glibc and successful matc version check before
configuring the viewer. The older source-build helper is retained as a
possible Ubuntu 24.04 compatibility path, not invoked by routine CI.
The [Ubuntu 26.04 run #52018880400](https://github.com/CST-Modelling-Tools/tonatiuhpp/actions/runs/52018880400)
verified the official SDK, executed matc, compiled the material and C++
sources, but failed at final linking on `XGetWindowAttributes`
(`libX11.so.6: DSO missing from command line`). The upstream Linux release
build script enables WebGPU (`-W`), and its backend CMake links X11, XCB
and the monolithic `webgpu_dawn` archive. The prototype now mirrors those
dependencies: imported X11/XCB targets after the static link group, and
Dawn inside the group. Official Linux SDK validation requires
`libwebgpu_dawn.a`; the optional source-built non-WebGPU SDK remains
supported by CMake. No new viewer backend or scientific behavior is enabled.
[Run #52019738409](https://github.com/CST-Modelling-Tools/tonatiuhpp/actions/runs/52019738409)
subsequently passed the official SDK and matc checks, native compile/link,
19 Python tests, geometry CTest and offscreen CLI help. M2.3 compile
feasibility is closed; Windows/macOS passed earlier revisions and still
require same-revision confirmation before production integration.
The maintainer has approved Ubuntu 26.04 LTS as the new production Linux build and release baseline. The official SDK is the preferred integration route; Ubuntu 24.04 compatibility is no longer a release requirement. Full production CI, native embedded rendering, runtime packaging and installer acceptance on the new baseline remain separate validation gates.

M3.1 adds a second CTest for the renderer-independent scene contract;
the 19 Python tests and both CTests are display-free; offscreen
`--help` checks Qt startup, not graphics device creation. Evidence includes
SDK provenance, configuration, JUnit and help output when available.
No packages are published.

Use `experiment/filament-linux-ci` for the corrective Linux-only push;
`experiment/filament-ci` retains the full matrix. The workflow has no
production pull-request or master-push trigger. Manual dispatch becomes
available after the workflow exists on the default branch. The prior
Windows/macOS results predate the small cross-platform report fix; native
Windows incremental report validation and final full-matrix verification
remain required before integration. Hosted runners do not establish native
graphics acceptance. Physical Linux/macOS rendering checks (including selection,
shadow quality and antialiasing) remain mandatory before production
integration. No merge is implied by successful CI.

## M3.1 — renderer-independent scene data

See [architecture contract](../renderer/README.md). The prototype now
builds the same synthetic field as a canonical Z-up value snapshot, then
maps it to Filament Y-up only at the graphics boundary. Stable H IDs,
positions, triangle topology, visual colors, shadow flags, batching and
nearest picks are preserved by CPU regression tests. The original field
generator and tests remain as the oracle. The benchmark report schema,
camera, light, shadow and AA settings are unchanged. The maintainer accepted the M3.1 Windows build, both CTests, 19 Python
tests and visual checks. Same-revision cross-platform testing remains open.

## M3.2 — native backend boundary

The toolkit-independent session and native Filament adapter separate GPU
resource lifetime, camera, light, shadow and selection configuration from
Qt input and benchmark reporting. There are now three independent CTests
and the same 19 Python tooling tests. The report schema and CLI are
unchanged. See [the presentation contract](../renderer/README.md) for
limits and ownership rules. Validate a fresh native benchmark report with
1k panels, both shadow settings and Vulkan 4x MSAA, then inspect the
three-panel fixture and 70k field (orbit, wheel, select and clear, S, R,
close). These remain visual tests, not evidence of physical optical
equivalence.

## Scaling diagnostics — after visual acceptance

```powershell
$root = Join-Path $HOME ("TonatiuhPP-Filament-M2-" + (Get-Date -Format yyyyMMdd-HHmmss))
python experiments/filament/benchmark.py --exe build-filament/tonatiuhpp-filament.exe --output $root --backend opengl
Import-Csv "$root/summary.csv" | Format-Table mirror_count,shadows,repeat,backend,median_frame_ms,p95_frame_ms,skipped_begin_frame -AutoSize
```

The harness accepts `--aa MODE`; use separate new output directories per mode.
The v2 JSON and CSV record the mode and configured MSAA sample count,
and the validator rejects mismatched AA settings and obsolete v1 reports.
Defaults: 1k/10k/70k/100k panels, two repetitions, alternating shadow
order, 30 discarded and 60 measured intervals. Keep the native window
visible, use the same display and avoid competing work. The harness stops
on failure and retains completed raw JSON/console logs. It checks requested
counts, actual resolved backend, matrix payload, CPU reference pick,
shadow setting and sample counts. An automated PASS is not visual acceptance.
Frames are measured between successful endFrame submissions, including GUI
event pacing and skipped attempts, not GPU completion or display presentation.
Do not compare the values directly with Coin render-call timings or Qt Quick
3D frame-swap timings. Matrix payload is not process/GPU memory. Assembly
and first-submission timing are not Tonatiuh++ scene construction timings.

## Next decision gate

Check full-field and close views on representative Intel/AMD/NVIDIA and
Apple hardware with the appropriate native backends before choosing a renderer.
Compare real workloads with equivalent geometry, resolution, shadows and
interaction, and measure process memory. Prototype picking is CPU reference
picking, not yet integrated with production occurrence identity. If the
visual/portability gates pass, build a read-only adapter for authoritative
Tonatiuh++ scene snapshots, preserving transforms, identity, materials,
selection, undo/redo, editing and scripting. Retain Coin/SoQt as the production
renderer until validated. Before any production integration run the normal
cross-platform builds and regression suites plus the canonical 500M exact
scientific grid acceptance against the unchanged frozen reference.


## M3.3.2 — existing Tonatiuh++ scenes

Build the opt-in native extractor described in [renderer/README.md](../renderer/README.md).
Export an existing supported scene to a new JSON file with the updated
extractor, then run:

```powershell
.\build-filament\tonatiuhpp-filament.exe --snapshot "C:\path\scene.json" --backend vulkan --shadows on --aa msaa4
```

The snapshot option is interactive only and cannot be combined with
`--count`, `--fixture` or `--output`. Drag to orbit, wheel to zoom, click
to highlight the nearest selectable occurrence, click empty space to
clear, S to toggle visual shadows and R to reset. Exact coincident
occurrences may be visually indistinguishable; their IDs remain distinct.
The viewer opens the JSON read-only, needs no Coin or application plugin
libraries, and uses the SDK-matched opaque and transparent material packages
built beside it. The v3 snapshot provides the saved Sun direction, authored flat World
terrain and display finish; old v1/v2 JSON files must be re-exported. The lighting intensity and
legacy color mapping are approximate display settings, not physical quantities. Native scene animation, full appearance fidelity,
large-scene performance comparisons remain pending; M3.7.1 below implements explicit native instancing.
The existing synthetic benchmark commands and report schema are retained.


### M3.3.2 World correction visual checks

Re-export `experiments/renderer/native/world-shadow.tnhpp` and the real
field using the updated native extractor. Open them with Vulkan and MSAA4,
then repeat with OpenGL. The analytic scene should show three panels, a
filled ground with grid and cast shadows, partial H1 shading (19.68 m²)
and unshaded H2. Press S to compare identical camera positions with shadows
on/off; inspect several viewpoints for unstable artifacts. The field should
display 3,944 authored surfaces, mirrors, pylons and the
authored planar terrain. Clicking terrain clears selection. The viewer logs
saved solar angles and terrain geometry. A grid-only scene has no filled
shadow receiver; translucent surfaces do not cast shadows. External OBJ
terrain is not supported. No scientific inference is made from the GPU
shadow-map appearance.


### M3.3.2 reflective mirror correction

Native snapshots default to `--mirror-finish reflective`: opaque mirror
candidates use a lightly tinted metallic material (metallic 0.90, roughness
0.12). Other display materials retain their original treatment. An
illustrative sky and ground cubemap is generated deterministically on the
CPU, prefiltered with GGX, and uploaded with five roughness mips. No image
download, cmgen tool, or additional dependency is required. The same
environment is used in `--mirror-finish matte` for direct comparison, when
supported. If RGBA16F is unsupported, the reflective mode reports the
limitation and matte mode uses constant ambient light.

Export `experiments/renderer/native/reflective-display.tnhpp` and open its
v3 snapshot using Vulkan and MSAA4, then OpenGL. The console should report
two mirror display candidates. Orbit to observe changing sky reflections
on the planar and curved mirrors; the absorber and translucent surface
must not acquire that finish. Compare with `--mirror-finish matte`, check
selection restoration and use S to toggle visual shadows. Repeat with
the actual field after this fixture passes. The procedural environment
represents distant sky/ground only, not local scene reflections nor
calibrated solar radiance; directional Sun shadows are preserved, but
environmental reflection is not occluded by local geometry. Use matte
comparison for clear inspection of direct visual shadowing. Optical
reflectivity, slope error, actual mutual shading/blocking and power
remain the responsibility of the scientific ray tracer. Synthetic
fixtures and benchmark settings are unchanged.


### M3.3.3.1 — snapshot reload and projection validation

The native viewer now also supports P (toggle perspective/orthographic)
and L (load the current snapshot file again). The title reports the
projection and accepted revision number. The camera retains its angle
and relative zoom when a new revision changes the authored bounds;
shadows and mirror-finish selection are retained. R resets the orbit and
zoom, not the projection. Synthetic benchmark controls are unchanged.

For the first test, export `native/world-shadow.tnhpp` to a new snapshot
and `native/sync-after.tnhpp` to a separate file. Start the viewer with
the initial snapshot. Test picking, resize and zoom in both projections;
select H0, and replace the initial JSON with the separately exported
edited JSON (after the writer has finished). Press L. Four authored
surfaces replace three, H0 moves and keeps its selection despite the
changed ordinal, H1 disappears, H3/H4 appear, and the saved Sun/terrain
change. The viewer reports the new revision. Repeat with H1 selected
in the original revision; its selection clears. Test an invalid JSON
candidate: L must report rejection without changing the displayed revision.
Restore a valid file and verify another L succeeds. Never change the native
scene in the renderer; export a new snapshot through the existing extractor.

Run on Vulkan and OpenGL. A full rebuild is intentional for this proof
of concept; a failure after old GPU resource teardown exits visibly.
Selection matching is by unique authored URL and shape type, not a
permanent object ID. Live tracking, ray overlays and native camera
synchronization are not yet implemented.


### M3.3.3.2 — saved native camera

Re-export a native project to obtain the v4 snapshot (optional
`world.camera`). Existing v3 snapshots can still be opened in orbit
mode, but contain no saved camera. Start the new snapshot using
`--camera saved`. The console logs the saved native values. C alternates
between saved and free orbit modes; while following the saved camera,
drag/wheel, P and R do not change that camera. Click selection and S/L
remain available. This is intentionally a fixed authored view, not live
production camera navigation.

The original world-shadow fixture has a saved oblique perspective camera
(position 5,-25,25; rotation 0,-45; angle 45). Its edited sync-after
revision uses a top-down orthographic camera with azimuth 30, height 36
and position 2,1,25. Export both to separate v4 files; open the first in
saved mode and reload the revised snapshot with L. Verify the change in
view and projection, preserved or cleared selection as appropriate, and
switch back and forth with C. Resize to portrait and landscape and check
picking. A missing camera during a saved-mode reload is rejected; switch
to orbit before intentionally loading a camera-less snapshot. Repeat
with the actual field on Vulkan and OpenGL, compare with the production
Coin viewport using a similar aspect ratio (not pixel-identical shading
or clipping). The geometry, tracking and physics remain authoritative
in the production scene. The standalone viewer is only an integration
test; the planned production viewport will replace Coin visualization.

### Live application bridge (M3.3.3.3)

With the optional native GUI publisher described in
[the renderer contract](../renderer/README.md), open its complete JSON
using `--snapshot PATH --follow --camera saved`. The window now follows
published changes automatically, displays the accepted revision and LIVE
or LIVE STALE status, and preserves GPU resources for camera-only changes.
In independent orbit mode the latest saved camera is still available via C.
Live full-scene changes clear selection conservatively and reinitialize the
same resolved backend. Manual L remains available. Do not confuse this
developer-only two-process bridge with the final embedded viewport; there
is still a complete CPU parse of each accepted update, and scene/World
changes require full GPU reassembly. It does not publish photons or ray
overlays or calculate scientific shadows.


### M3.3.4.1: developer embedded bridge module

Configure the existing standalone Release build with
`-DTONATIUHPP_FILAMENT_EMBEDDED_MODULE=ON`. Build the same pinned SDK,
materials, and `tonatiuhpp-filament-bridge` shared library. The module
exports only its versioned C entry point (no SDK or Qt object ABI crosses
the host/module boundary); it owns all engine resources and destroys them
before the host releases the native surface. The normal executable and
geometry-only build remain available. On Linux the official SDK and module
use Clang/libc++; the Qt host retains its existing compiler/ABI. Shared-library
linkage and native child-window rendering still require native verification
on each OS. Linux xcb is required; Wayland native embedding is not supported
in this experiment.

`prototype.embedded_camera_contract` checks C camera/API conversion and
navigation math without graphics dependencies.
`prototype.filament_bridge_module` verifies the compiled library export,
ABI, missing-session validation and exception containment without a GPU.
These checks do not replace the real embedded visual and scientific gates.
See `../renderer/README.md` for the opt-in GUI flags, environment and controls.


### M3.3.4.2: bridge ABI v2

Rebuild the bridge whenever updating the embedded GUI to this milestone.
The v2 table adds a validated ray-overlay transfer (world points, per-ray
lengths and two visibility bits). The module generates separate line and
point index buffers using the existing SDK-matched unlit `grid.filamat`;
no new material package or external dependency is required. Visibility
changes reuse uploaded geometry, and overlay resources are destroyed
independently of scene meshes. Point rasterization and line visibility
require actual GPU visual validation on each backend.

### M3.4: bridge ABI v3

The embedded bridge exports `tpp_filament_bridge_v3`; host and module
must be rebuilt together. Material/mesh/combined rendering and aim state
are forwarded without changing snapshot geometry or tracing. The bridge
uses the additional SDK-matched `hud.filamat` (built automatically with
the other materials). The new independent viewport parity test checks
navigation, wire topology, screen-space indicator placement and empty
scene bounds. See the [native validation checklist](../renderer/README.md#m34-native-viewport-functional-parity-candidate).
Windows CTest discovers Qt from its configured imported target. Manual
GUI launch still uses the application's build-local runtime PATH helper.

### M3.5: persistent scene revisions (ABI v4)

Rebuild both the embedded GUI and bridge; the required entry point is now
`tpp_filament_bridge_v4`. Existing material packages remain SDK matched.
The native engine, swapchain, renderer, view and camera survive scene updates.
Compatible changes update existing transforms and tint parameters; other
changes rebuild scene resources without recreating the rendering context.
The host republishes selection, ray overlays and display mode using the new
revision's occurrence table. Renderer failures fall back to Coin.

Set `TONATIUHPP_FILAMENT_AUTOMATIC_INSTANCING=1` before starting the GUI to
evaluate SDK automatic instancing of compatible geometry/material instances.
Unset it (or use 0) for the control. This is distinct from explicit synthetic
field instancing and is not yet a demonstrated native hardware speedup.
The console reports the effective engine setting and each scene revision
(`initial`, `incremental`, `scene-rebuild`), and its surface count. Internal profiling timers have been removed; measure performance externally.
Use identical saved fields, backend, viewport, shadow and camera settings,
and repeat the same scripted or manual edit sequence for both settings.
Camera-only actions must not create scene revisions. Test structural edits,
selection, mirrors, shadows, overlays, mesh modes and switching back to Coin.
Native SDK and scientific regression validation are required before acceptance.

### M3.5 colour editing and selection correction

Rebuild the three changed material packages (heliostat, transparent, mirror)
with the pinned SDK via the normal CMake build; the GUI/bridge ABI remains
v4. Matte surface diffuse controls the PBR base colour directly and ambient
controls a separate bounded visual fill. Mirrors retain the reflection
environment and independent diffuse tint and ambient fill. Selection uses
yellow depth-tested local bounding-box outlines without replacing any
surface's material; the synthetic benchmark retains its original selection
behaviour. See the [presentation contract](../renderer/README.md) for the
display-only approximation and resource lifetime.

Use the native world-shadow fixture for independent ambient/diffuse edits
while selected and deselected. Verify each compatible edit logs
`incremental`, visibility/alpha class edits log `scene-rebuild`, and the
outline follows translation, rotation, scaling, undo/redo and multiple
selections in material, mesh and combined modes. Check opaque mirrors,
transparent objects and the actual field with Vulkan and OpenGL before
measuring performance. No exact Coin colorimetry or scientific shadow-map
equivalence is asserted.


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

### M3.7.4 — startup renderer policy

The embedded application now automatically attempts Filament where the native
runtime and supported platform are available, unless a saved renderer choice
or session override selects Coin3D. See [renderer startup and recovery](../renderer/README.md#m374--default-viewport-candidate).
The existing embedded camera contract test covers the independent preference
policy; no new test executable or bridge ABI change is required. Native Windows,
Linux and macOS acceptance remains distinct from compilation and contract tests.
