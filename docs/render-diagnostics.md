# M5.2 rendering bottleneck diagnostics

M5.1 compact/shared meshes were reverted: for 70,000 unique-focus
parabolic mirrors, median render calls did not materially improve, and
construction became approximately 12–13% slower. No production change
from that experiment is retained.

M5.2 uses a test-only subclass of the existing Coin highlight render
action. It is compiled only in native GUI benchmark builds and selected
only by the explicit graphics-benchmark diagnostic environment flag.
It retains the existing highlight action behavior and observes its
outer node apply call with an active Qt OpenGL context. Normal production
executables contain no diagnostic action or frame timing hooks. The
scientific kernel, scene geometry, and rendering algorithms are unchanged.

Run the existing benchmark driver with --surface parabolic (individual
exact focal lengths) or --surface planar, and --render-diagnostics.
The ordinary orbit and its existing summary are retained. The additional
diagnostic passes each use eight warm-up frames followed by the requested
frame count, with the same viewport and camera orbit.

* full_async: normal scene and camera without explicit GPU synchronization.
* full_sync: same scene with glFinish before and after the render action.
* away_sync: opposite viewing direction at the same camera locations.
* full_culling_sync (shadows off): full view with selection-root culling ON.
* away_culling_sync (shadows off): away view with selection-root culling ON.
* invisible_sync (shadows off): force invisible draw style in the scene
  branch; traverses the graph without ordinary visible surface rendering.
  This control can change caching and state processing, so it is not an
  exact measurement of traversal-only cost.

The test restores prior presentation controls before finishing. Nothing
changes the authored document or is saved. The existing benchmark runs
in isolated settings and the native test must report PASS. The extra
CSV contains median camera update, synchronous viewer render, outer Coin
action, pre/post glFinish waits, time outside the action, p95 render
and the actual GL renderer/vendor/version. Complete per-frame samples
are retained in native_report.json. All times are wall times; glFinish
post-wait measures outstanding GL work, not total GPU execution.
Coin action time includes traversal, OpenGL/driver submission, implicit
synchronization, shadow passes and possible GPU waiting. Time outside the
action can include surrounding viewer work and buffer swap. These
intervals are not independent CPU and GPU utilization measurements.
The away control and invisible control do not independently count draw
calls or culled shapes. An external graphics profiler may be needed if
the dominant cost remains ambiguous.

Example (native desktop, Release, GUI benchmark ON and construction,
phase and Coin sensor timing OFF):
  python scripts/performance/benchmark_graphics.py --gui build/bin/Release/tonatiuhpp-gui.exe --scene examples/benchmarks/cylinder.tnhpp --surface parabolic --render-diagnostics --counts 1000 10000 70000 --frames 24 --repeats 2 --output <new-folder>

Use a visible, unobstructed viewport, AC power and unchanged driver and
resolution. Compare shadow states and repeated measurements; do not
infer a speedup from one synchronized control. Restore the normal Release
build before distribution.

## Local M5.2 findings and next experiment

Windows Intel UHD Graphics (OpenGL 4.6, driver 32.0.101.7088),
70,000 unique-focus parabolic mirrors, two repeats: full async render
median averaged 53.06 ms with shadows and 60.30 ms without. Full sync
without shadows averaged 85.05 ms, versus 16.38 ms looking away and
16.46 ms with invisible draw style. Full sync Coin action medians
averaged 63.34 ms versus 7.99 ms with invisible geometry. Root culling
did not materially improve full-field rendering. This implicates visible
geometry processing and submission, but does not separately identify
CPU driver and GPU costs. These are one laptop's diagnostic observations,
not a hardware-independent performance guarantee. M5.3 is an isolated
matched-workload [instancing experiment](instancing-experiment.md),
not a replacement for the existing viewer.
