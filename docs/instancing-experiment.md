# GPU instancing feasibility experiment

This is a benchmark, not a production renderer. The native graphics
benchmark still builds and renders the real Coin scene first. The additional
experiment uses an unshared Qt offscreen desktop OpenGL context requesting
3.3 core; neither the viewer context nor the scientific scene is modified.
The original Coin traversal and viewport are checked again afterward.
Normal executables (GUI benchmark OFF) do not compile the experiment.

The two paths use the same synthetic six-vertex panel, individual poses and
focus coefficients (planar or varying parabolic), shader, camera orbit,
RGBA8/depth framebuffer and viewport. The first path submits each panel
individually; the second uses a static instance buffer and one instanced
draw. Four paired warm-ups precede alternating-order measured pairs.
Explicit GPU completion is included in each measured interval; readback
is excluded. Every measured pair must have exactly matching RGBA pixels
and at least 1% non-background coverage. This is a feasibility comparison
of like GL workloads, not a direct measurement of speedup against Coin.
The panels are synthetic two-triangle geometry, not an extraction of the
actual scientific shape meshes. Shadows, picking, editing, tracking,
visibility management and real-model parity are not implemented here.

Capability detection is independent of GPU vendor. An unavailable
desktop 3.3 context or missing entry point produces UNAVAILABLE with
a reason, not a performance pass. Shader, framebuffer, GL and pixel
failures reject the experiment. No production fallback selector is
implemented because the existing renderer remains the only production
path. An isolated core context succeeding does not prove that the Coin
viewer context can host the same path. A future implementation needs
real scene geometry, capability-based dispatch and automatic fallback,
visual and interaction equivalence and platform/hardware coverage
(Windows, Linux, macOS; Intel, AMD, NVIDIA, Apple where available).

Enable BUILD_TESTING and TONATIUHPP_ENABLE_GUI_BENCHMARK in a Release
benchmark build; keep construction and phase instrumentation off.
Run benchmark_graphics.py with --instancing-probe --shadows off and
--surface planar or parabolic. The additional instancing-probe.csv
reports capability, device, framebuffer size, median completed draw
times, paired speedup, minimum visible pixels and maximum differing
pixels. Raw pairs are retained in native_report.json. Repeat at 1k,
10k and 70k mirrors; do not compare the isolated GL times directly
to full Coin viewer times or infer a production FPS improvement.
For v0.1.8.31 keep the experiment opt-in and defer production integration.


## Local feasibility results

Windows Release benchmark, Intel UHD Graphics, desktop OpenGL 3.3,
driver 32.0.101.7088, unique-focus parabolic panels, 24 measured
frame pairs per run:

| Mirrors | Repeat | Individual median (ms) | Instanced median (ms) | Paired speedup | Different pixels |
|---:|---:|---:|---:|---:|---:|
| 10000 | 1 | 7.6897 | 1.0299 | 7.50x | 0 |
| 10000 | 2 | 7.8834 | 1.0942 | 7.31x | 0 |
| 70000 | 1 | 35.3868 | 1.3006 | 27.01x | 0 |
| 70000 | 2 | 34.48155 | 1.35485 | 25.23x | 0 |

All four runs passed. Hardware instancing feasibility is demonstrated
on the tested platform. No production viewer acceleration or universal
hardware compatibility is claimed. Production integration is deferred
to v0.1.8.32.
