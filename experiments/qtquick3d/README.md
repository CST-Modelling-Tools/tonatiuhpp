# Qt Quick 3D visualization feasibility prototype

This is a stand-alone synthetic rendering experiment, not a new Tonatiuh++ viewer.
It does not link the scientific kernel, Coin3D, SoQt or the existing application.
No changes to the normal build, scene format, trackers, optical materials, photons,
ISPA, CPU ray tracing or reference artifacts are required. No runtime fallback
is necessary because the existing program is unchanged.

## Workload

One shared rectangle mesh and one immutable GPU instance table. The planar
layout matches the positions, dimensions (6 x 4.28 m), 8 m spacing, height
(2 m), and five alternating tilts of the established
`scripts/performance/benchmark_graphics.py` planar fixture. Tonatiuh coordinates
(x, y, z) are mapped to Qt (x, z, -y). Indices are stable from 0 to N-1.
The floor, lights, camera path and materials are synthetic and not matched to
the Coin viewer; they do not simulate optical reflection, shading or blocking.
Shadows here are conventional visualization shadows, not scientific results.

- Qt 6.6 or newer with Qt Quick 3D installed for the chosen compiler; C++17.
- Use the platform-selected hardware RHI first: typically D3D11 on Windows,
  Metal on macOS, OpenGL on Linux. Other supported hardware backends are
  explicit experiments, not automatic production fallbacks.
- Qt Quick 3D has commercial/GPLv3 licensing. Review distribution
  compatibility before adding it to any production dependencies.

## Build and validate

Windows (Developer PowerShell for the MSVC compiler matching the Qt kit):

```powershell
$qt = "C:/Qt/6.10.1/msvc2022_64"
$env:PATH = "$qt/bin;$env:PATH"
cmake -S experiments/qtquick3d -B build-qtquick3d -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=$qt"
cmake --build build-qtquick3d --parallel 4
ctest --test-dir build-qtquick3d --output-on-failure
python experiments/qtquick3d/test_benchmark.py -v
```

Linux/macOS: use the same standalone configure/build/test commands,
adjusting the Qt prefix, generator and executable suffix for your kit.
A graphics-capable native session is required for interactive and benchmark runs.
The instance-table self-test does not create a rendering window.

Run the executable with `--count 1000 --shadows on` for interactive smoke.
Drag to orbit, wheel to zoom, click a mirror to identify its stable index and
highlight it. Repeat with shadows off and zoom in to verify visual shadows
actually differ. A PASS report verifies a representative instance ray-pick and
a hardware backend, not shadow correctness or every possible pick.

Run the Python harness with `--exe PATH --output NEW_DIRECTORY`. Defaults:
1k/10k/70k/100k, shadows on/off, 30 discarded and 60 measured intervals, two
repetitions with alternating shadow order. Cases are sequential; keep windows
visible, do not move or resize them, and avoid competing workloads. Each case
retains a JSON report, backend/driver console log and a CSV row. A failed
case stops the run and preserves completed evidence. Use `--backend opengl`
for a separately labelled backend comparison, not to replace the native
default. Unsupported/software graphics or a failed identity probe are not PASS.

## Interpretation and next gate

Frame intervals are measured between GUI-thread deliveries of Qt
`frameSwapped` notifications and include presentation/vsync pacing, not GPU
execution time or a synchronized render-call duration. Compare within this
prototype on the same display and backend. The old Coin benchmark measures
explicit render calls; ratios between them are not rigorous speedups.
Instance-table bytes are not process or GPU memory; table construction is
not Tonatiuh++ scene construction. No scientific computation is performed.

Before integration: check Qt 6.6 and the current developer kit on Windows,
Linux and macOS with real hardware, verify visual shadows and identity in
both manual and automated picking, measure matched workloads and memory,
test full scene projection/navigation, editing, occurrence identity,
materials and visibility, and preserve the existing renderer until validated.
A future adapter must derive immutable render snapshots from the authoritative
scene rather than replace scientific geometry. Run unchanged normal Release
regressions and full scientific acceptance before any production change.


## M1 closeout (2026-12-26)

The maintainer passed the native geometry CTest and all three Python report
tests. On the Intel UHD Graphics laptop (driver 32.0.101.7088), the
1,000-panel hard-shadow fixture improved with tuning, but the 70,000-panel
fixture continued to display incorrect, camera-dependent shadows with
both D3D11 and OpenGL. The 32-bit shadow map experiment emitted repeated
missing-combined-sampler warnings. Disabling mirror shadow reception did
not resolve the ground artifacts and is not acceptable for mutual shadowing.
No comparable scaling timings or cross-platform hardware results were
collected. M1 is closed as an unsuccessful production feasibility gate,
not as a conclusion about all Qt Quick 3D implementations or GPUs.
Keep the experiment and the maintainer's local diagnostic settings intact.
M2 investigates an independent Filament renderer before any production change.
