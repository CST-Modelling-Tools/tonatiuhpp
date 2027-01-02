# Native graphical performance benchmark (M3)

> Historical graphics measurements from the Coin/SoQt-based releases. Their dependency bootstrap, patches and instrumentation are no longer part of v0.2.0.0's source-build workflow; consult Git history to reproduce those old releases. See [current developer setup](developer-setup.md).


**Current boundary:** optional graphics measurements run against the separate, noninstalled `tonatiuhpp-gui-acceptance` test host, built with `BUILD_TESTING=ON` and `TONATIUHPP_ENABLE_GUI_BENCHMARK=ON`. Internal render-action and construction diagnostics have been removed; old diagnostic commands and recorded results below are historical. The normal application is not instrumented for benchmarks.

The benchmark is intended for engineering comparisons of Coin/SoQt visualization, not scientific acceptance. It is not a new viewer or a new ray tracer. Configure the GUI with `BUILD_TESTING=ON` and `TONATIUHPP_ENABLE_GUI_BENCHMARK=ON`; the latter option defaults to OFF. The instrumentation is preprocessed out of ordinary GUI builds. The scientific kernel, script runtime and CLI are unmodified. Do not enable the benchmark in release packaging.

## Workload

The Python driver creates an unsaved scripted field containing 1,000, 10,000, 70,000 or 100,000 separately named planar specular mirror occurrences, on an 8 m grid with 6 × 4.28 m mirror faces and deterministic tilt variation. This is a representative visualization stress fixture, not a complete tower plant, tracker system or optical calculation. Each case is a new process with disposable settings and a small startup scene that the script replaces. It executes the actual GUI Script Editor. The scene tree must contain the requested number of mirror branches and the expected first and last shape. The only modified visualization setting is the shadow group's activation, using the existing Coin field.

A 45-degree perspective camera follows a full orbit looking at the centre, at altitude 0.7 times its radius. Radius scales with field extent. For each case an untimed GL traversal probe verifies real rendering; the probe is removed before the 8 warm-up frames and timed orbit so it cannot change normal caching in those frames. No frame-by-frame instrumentation runs in an ordinary executable.

## Run on a native desktop

Use the repository root and an activated Python virtual environment. For memory sampling install optional `psutil` in that environment; the benchmark works without it, reporting missing memory measurements as null. Use an operational display, AC power and a consistent graphics driver, window dimensions and power scheme. Do not minimize or cover the viewer during recording.

```powershell
cmake -S source -B build -DBUILD_TESTING=ON -DTONATIUHPP_ENABLE_GUI_BENCHMARK=ON
cmake --build build --config Release --parallel 1
python scripts/performance/benchmark_graphics.py --gui build/bin/Release/tonatiuhpp-gui-acceptance.exe --scene examples/benchmarks/cylinder.tnhpp --counts 100 --frames 8 --output "$HOME/TonatiuhPP-Graphics-Smoke"
```

Choose a **new output directory** on each invocation. Once the smoke passes, use `--counts 1000 10000 70000 100000 --frames 60 --repeats 2` and a new output directory. Default process timeout is 1,200 seconds; failed cases preserve their logs and partial reports, and stop the run. The two shadow orders alternate across repeats. A smaller workload can be run before attempting the largest case on memory-constrained machines. A full benchmark is manual, not a CI throughput gate.

## Interpret the results

- `script_s` is synchronous GUI script execution, including scene insertion and any work performed during that action. Shadow activation for the orbit is set afterward, so this is not construction with shadows disabled.
- `first_explicit_frame_ms` is the first requested render at the orbit start, **not** time to first painted window or a cold GPU initialization measurement; normal rendering may already have occurred during construction.
- Each `frame_ns` sample measures wall-clock time for camera field updates plus the explicit synchronous viewer render call. The median, nearest-rank p95, maximum and reciprocal mean (render calls per second) describe this workload. They are not isolated GPU execution times, display refresh counts, or an end-to-end interactive input latency test. Swap synchronization, driver buffering, clipping and renderer state may affect timing. No extra GPU synchronization is imposed.
- Shadow activation is verified structurally, not by comparing pixels or testing hardware shadow support. Inspect both views visually before drawing conclusions.
- Memory samples are taken externally every 250 ms and report process RSS and, where supported, private memory. These are sampled peaks, not exact peak allocations or GPU memory.
- JSON archives include raw frame samples, executable and fixture hashes, platform and render-action viewport dimensions. The untimed probes read the real Coin GL render action before and after the orbit and verify its dimensions against the native Qt rendering surface (logical or DPR-scaled); a default 100 × 100 or undersized viewport is rejected. Compare only matching workload, camera and viewport; record graphics adapter/driver and OS power settings alongside results. No speedup is claimed from an instrumentation-only change.

The driver leaves the normal installation untouched. Return to the ordinary configuration after measurements:

```powershell
cmake -S source -B build -DTONATIUHPP_ENABLE_GUI_BENCHMARK=OFF
cmake --build build --config Release --parallel 1
ctest --test-dir build -C Release --output-on-failure
```

Keep these baseline archives outside the repository. Later rendering optimizations must preserve authored occurrence identity, picking/editing, visual correctness and scientific results. Repeat the same benchmark configurations before accepting a performance gain.


## Historical M3 baseline and M4.1 construction investigation

The M4.x notes below document historical profiling builds and results, not current configuration instructions. The internal construction, Qt dispatch and redraw instrumentation and its CMake switch have been removed. The external construction runner supports script-level checkpoints without native timing logs; legacy log parsing remains available for old measurement artifacts.

Maintainer-reported Windows Release graphical baseline at 1103 × 750 pixels: four successful cases per field size (two repeats per shadow setting).

| Mirrors | Mean GUI script time (s) | Mean render calls/s, shadows on | Mean render calls/s, shadows off |
|---:|---:|---:|---:|
| 1,000 | 0.515 | 56.55 | 60.56 |
| 10,000 | 5.215 | 52.36 | 59.45 |
| 70,000 | 478.619 | 15.36 | 15.25 |

The 100,000-mirror shadows-on case was interrupted after about 381 s with the report still at `constructing scripted field`; private memory was about 1853 MiB and still increasing. This is not a completed benchmark or proof of a memory leak/deadlock. Preserve the 12 completed cases as the original baseline. The roughly 92-fold script execution increase for a sevenfold increase in mirror count motivates construction diagnostics before renderer changes.

### Construction diagnostic build

Enable both optional CMake switches (plus BUILD_TESTING). The construction switch adds native clocks and aggregate counters only to the diagnostic build; `TONATIUHPP_CONSTRUCTION_DIAGNOSTICS=1` is set by the diagnostic runner in its subprocesses only. When the CMake switch is OFF the C++ instrumentation macros expand to no-ops, including runtime gating. Normal rendering benchmark scripts remain unchanged.

```powershell
cmake -S source -B build -DBUILD_TESTING=ON -DTONATIUHPP_ENABLE_GUI_BENCHMARK=ON -DTONATIUHPP_ENABLE_CONSTRUCTION_TIMING=ON
cmake --build build --config Release --parallel 1
python tests/tooling/test_construction_diagnostics.py
```

Run `scripts/performance/diagnose_construction.py` with `--gui build/bin/Release/tonatiuhpp-gui.exe --cli build/bin/Release/tonatiuhpp-cli.exe --scene examples/benchmarks/cylinder.tnhpp --output <new directory> --counts 100` for the smoke test. Then use `--counts 1000 10000 20000 40000` and a fresh output directory. Both hosts execute the same fixture (matching SHA-256), without tracing. GUI additionally renders eight measured frames. Do not retry 100k until the nonlinear stage is understood.

Each case has separate progress CSV files at 5,000-mirror intervals and before/after clear and insertion; the final partial interval is also recorded. This coarse script clock uses Date.now (wall clock, millisecond resolution). Native stderr contains monotonic begin/end records for whole phases and cumulative call counts/durations at the first call, every 5,000 calls and normal thread shutdown for the instrumented operations. Logs flush on each record. If interrupted, inspect the raw stderr and last successfully written progress file. Completed cases are summarized immediately in summary.csv/JSON. Native phase logs are extracted into construction-phases.txt on successful completion.

The native diagnostic covers the shared JS evaluator and NodeObject creation/field/factory calls, TShapeKit graphical-update callbacks, clear/insert adapters, GUI undo insertion, instance-tree construction, symbolic registration, model notification, light-preview bounds/box updates and GUI explicit garbage collection. First explicit rendering is measured by the existing GUI benchmark. Native call totals may overlap each other and the enclosing phases; do not sum them as exclusive times. Headless may skip actual GL geometry generation through its presentation bridge; the callback timings alone do not prove GPU work. Script residual time includes VM execution, implicit GC, wrapper lifetime management and other uninstrumented calls; a residual is not proof of any one cause. Diagnostic times are not comparable to the ordinary M3 throughput baseline because measurement itself adds overhead.

Native Windows smoke and scale measurements remain pending. After diagnosis restore both switches to OFF, rebuild and run the complete CTest suite and lambda audit. Do not include an instrumented executable in a production package.

## M4.2: isolate delay-sensor queue scaling

M4.1 measured 40,000 mirrors at 63.296 s (GUI) and 68.944 s
(headless) for detached construction, versus 0.331 s and 0.051 s for
document insertion. The shared insertSurface call alone accumulated
43.216 s in GUI and 46.344 s in headless; createShape accumulated
approximately 11–12 s. These results rule out document insertion as
the dominant measured construction phase, not all rendering overhead.

The diagnostic build now subdivides createShape into allocation, attachment
and wrapper creation, and insertSurface into service lookup, factory creation,
shape field assignment, default profile creation, profile field assignment
and wrapper creation. These are nested timings; do not sum them with their
enclosing totals. The normal build still compiles every timing site out.

The Coin fork's nonzero-priority delay queue previously scanned the sorted
list when inserting each sensor and shifted remaining entries on removal
from its front. A separate dependency candidate uses a deque with a constant
time append for the common equal-priority case and front removal, and a
binary upper-bound search for other insertions. Interior insertion and
arbitrary cancellation can still be linear. Priority and FIFO ties,
immediate and timer queues, idle-only deferral, reinsert semantics and
existing locking/notification behavior must be retained. No optical
algorithm or random stream is changed by design.

Validate the original and candidate Coin binaries with the same Tonatiuh++
executable hashes, fixture hashes and build flags. Keep the two runtime
directories separate and record the Coin DLL hashes as well. Compare
detached construction and full script wall time for 10k and 40k mirrors
before attempting 70k or 100k. Run the ScientificCoinDelayQueue tests against
both libraries (priority, FIFO, cancellation, priority changes, immediate
and idle processing, rescheduling and a large equal-priority queue).
Then restore normal timing switches to OFF, run the complete CTest suite
and lambda audit, and require the canonical 500M binary flux-grid exact
match with v0.1.8.30. No dependency update is accepted until those checks
and native graphical selection/editing checks pass. The candidate's speedup
and scientific equivalence are not yet established.

## M4.4.1: deferred processing diagnostics

Windows same-toolchain A/B (MSVC 14.51.36231, identical diagnostic
Tonatiuh++ executables): the 40k detached construction time fell from
69.329 s to 7.571 s headless and from 63.871 s to 7.966 s GUI.
The optimized DLL also completed all 100k graphical cases. At 100k
the detached stage took 35.244 s headless and 35.349 s GUI, but the
GUI script took 290.409 s including deferred processing. The 100k
graphics case used approximately 3 GiB sampled private memory and
10–12 render calls/s. Scientific acceptance and the final dependency
integration remain pending.

The next diagnostic isolates script console append and event-pump
calls (print, printTimed and editor messages). The diagnostic fixture
also records print_begin and print_end, and summary.csv adds print_s.
Normal graphical fixture content is unchanged. Coin's optional
COIN_TONATIUHPP_SENSOR_TIMING CMake switch defaults to OFF and is
private to SoSensorManager.cpp. Both diagnostic executables and
the diagnostic Coin DLL use TONATIUHPP_CONSTRUCTION_DIAGNOSTICS=1
in their subprocess environment. No scheduling, callback, event,
rendering or optical behavior is intentionally changed.

Enable both Tonatiuh++ construction and GUI benchmark switches,
and build the already optimized Coin candidate with the new sensor
timing switch ON. Keep the previously accepted-for-performance
candidate DLL and installed dependency untouched. Copy the new DLL
and rebuilt diagnostic executables into an isolated runtime directory.
Run diagnose_construction.py with --require-coin-timing (rejects
missing Coin records and GUI event-pump timing) and a new output
directory, starting with 100, then 10000 and 40000 mirrors.

The native stderr and construction-phases.txt preserve scope
begin/end and per-call-site, per-thread cumulative batch records.
Large delay passes (initial queue length >= 1000, read under the
existing lock) also emit their own phase boundaries. Counter
snapshots are written at the first sample, every 5,000 samples
and at normal thread shutdown. Batch totals can include later
rendering, teardown and nested calls; compare records in chronological
order around gui_print_events rather than treat all final totals as
exclusive costs. In particular callback time may include cancellation,
new scheduling and immediate queue processing; timer dispatch can
include delay dispatch. Do not add these inclusive numbers.
Diagnostic clocks and stderr logging perturb performance; use the
instrumented runs to locate costs, not claim release-mode speedups.

Run existing ScientificCoinDelayQueue tests on both DLLs and verify
normal builds emit no sensor timing records even if the environment
variable is set. Both Tonatiuh++ diagnostic CMake switches and
COIN_TONATIUHPP_SENSOR_TIMING must be OFF for production binaries.

## M4.4.2: symbolic scene-tree query cost

The 40k M4.4.1 run spent 25.233 s in the GUI print event pump,
including a 4.396 s large Coin delay pass. The difference is not
exclusive Qt CPU time; it includes remaining event processing.
The delay queue's ordered insertion and removal were only about
0.010 and 0.008 s cumulative, respectively. Prioritize GUI model
queries instead of further queue changes.

Use the diagnostic-only scene_tree_display and scene_tree_parent
batch counters for an identical 10k/40k fixture before and after the
model change. The display query formerly performed a full-scene
SoSearchAction for every label request. It now reads the existing
Coin-node-to-symbolic-occurrences index (logarithmic lookup, constant
time count), without a new cache or a separate invalidation mechanism.
The suffix counts actual symbolic layout occurrences, not Coin reference
counts or paths through non-symbolic graphical parts. Descendants of
shared groups count once per symbolic ancestor occurrence. Selection
path resolution remains unchanged. Model parent queries validate the
row already carried by a QModelIndex before falling back to the original
identity-based sibling search; the grandparent lookup is unchanged.

Both batch counters use TONATIUHPP_ENABLE_CONSTRUCTION_TIMING and the
existing runtime diagnostic opt-in. No clocks, counters, environment
checks or diagnostic calls remain at these sites in a normal build.
Compare diagnostic counters, print_s and script_s with the same Coin
DLL, build flags, viewport and fixture. Batch totals can include painting
and teardown after the print phase and are not exclusive phase totals.
Do not infer normal-release performance from instrumented timings alone.

Native scene undo/redo acceptance also verifies distinct copies, linked
groups and their descendants, shared rename, deletion, undo and redo
through the actual model's display and parent queries. This change is
limited to symbolic GUI presentation; it does not change ray tracing,
random streams, scene serialization or the shared instance builder.
Windows performance, native regression and final scientific acceptance
remain pending.

## M4.4.3: scoped Qt dispatch and actual viewer redraw diagnostics

M4.4.2 eliminated the full-scene display-label search (13 calls,
690.557 ms -> 0.127 ms at 40k), and both native scene Undo/Redo and
interactive surface-power acceptance passed. The candidate's final
print event pump still took 24.704 s, including a 4.555 s large Coin
delay pass. The first explicit rendering after script execution took
0.668 s and explicit GC 0.006 s; neither measures earlier implicit
rendering or deferred object destruction.

The existing construction timing option now also selects diagnostic-only
QApplication and SoQtExaminerViewer subclasses. In normal builds the
original classes are instantiated, and the script event-window macros
compile to no operations. No new runtime option, scientific path,
render scheduling, event pumping or shadow behavior is introduced.

With TONATIUHPP_CONSTRUCTION_DIAGNOSTICS=1, the three existing script
console processEvents calls capture Qt notify delivery on their own
thread. Nested pumps belong to the outer capture; nested Qt dispatches
are timed independently, and child durations are subtracted from the
parent's exclusive time. Counts, inclusive and exclusive wall time,
maximum single-event duration, numeric Qt type and longest-event
receiver class are recorded by category. Receiver names are copied
before delivery, since a deferred-delete event can destroy a receiver.
No per-event stderr writes or dynamic event-name aggregation occurs.
The original event handler is invoked exactly once.

The viewer's actualRedraw override forwards to the original SoQt
implementation exactly once. Scoped redraw records measure outermost
normal-scene redraw invocations during each event window, including
the first and longest durations; outside_event_ns classifies redraws
that *started* outside notify delivery, not exclusive time outside Qt
events. The gui_actual_redraw batch also measures redraws outside the
windows, including the explicit benchmark orbit. The hook measures
CPU-side elapsed wall time, not independently synchronized GPU time
or secondary overlay rendering. No GL synchronization is added.
Redraw and Coin timings overlap Qt event totals and must not be added
to them; inclusive nested event totals must not be summed either.
The difference between window elapsed and summed exclusive event
time includes dispatcher work/native callbacks outside notify and
measurement overhead, and is not necessarily idle time.

Run diagnose_construction.py with --require-coin-timing and
--require-gui-event-timing, first for 100 and then 10000 and 40000
mirrors. This validates the presence of the final print capture,
actual Qt dispatch and actual redraw records, writes
gui-event-windows.csv and gui-event-categories.csv per GUI case,
and preserves original record order in construction-phases.txt.
A completed window records zero redraws explicitly if none occurred.
The script fixture and all existing construction checkpoints are
unchanged. Use the same instrumented M4.4.1 Coin DLL in an isolated
runtime. The existing M3 shadows flag is applied *after* script
construction (to the explicit orbit); those shadow-on/off comparisons
do not isolate construction-time shadow cost. If the scoped redraw
is dominant, a separate controlled shadow experiment during
construction is needed rather than inferring it from the orbit.
Native validation and final scientific acceptance remain pending.

## M4.4.4 and M4.4.5: SoQt notification and timer scheduling

The 40,000-mirror Qt event breakdown motivated correcting SoQt's
GUI-thread detection, retaining pending worker notification requests until
delivery, and then avoiding repeated Qt timer restarts when the earliest
Coin timer's absolute deadline has not changed. Sensor processing and
optical calculations remain in their original paths.

In the Windows M4.4.4 experiment, final-print Qt meta-calls decreased from
41,907 to 69 and exclusive meta-call time from 16.377 s to 0.000116 s.
However, 80,076 synchronous Coin queue-change callbacks took 8.358 s
instead of 0.175 s. M4.4.5 therefore avoids redundant timer rearming.
The two-run ABBA comparison measured 18.383 s versus 5.972 s mean detached
GUI construction and 21.775 s versus 9.364 s mean elapsed script checkpoint
through final print for 40,000 mirrors (57.0% reduction). All seven
dedicated SoQt sensor and timer regression checks passed on Windows.

The combined candidate built 70,000 and 100,000 mirrors in 21.398 s
and 38.061 s GUI script time with diagnostics active. The subsequent
graphics benchmark (construction diagnostics inactive, shadows enabled)
measured mean script times of 20.201 s and 35.701 s, and mean median
explicit rendering-call times of 53.747 ms and 74.396 ms respectively.
These are development experiments, not controlled cross-version release
speed or scientific acceptance verdicts.

At the time of this experiment, the dependency manifest pinned SoQt to commit
cfc4fee34d003aa454aa55159828081fc7cbbe38 (v1.6.4). The combined patch
was maintained under third_party/patches; it is now retired from the current source tree.
The dependency builder validates exact patched Git tree identity and
includes patch bytes and pinned revisions in managed dependency cache
markers. It rejects unexpected modifications and mismatched revisions
rather than overwriting developer checkouts. Preserve and move an old
checkout before rebuilding with a changed pin or patch. The patch uses
zero-context hunks against the exact pinned commit to avoid trailing
whitespace in the nested patch artifact.

Production builds keep Coin sensor timing and Tonatiuh++ construction
timing disabled. The optional SoQt test target
tonatiuh_sensor_notification is available with SOQT_BUILD_TESTS=ON and
Qt6. Full normal Release tests, canonical scientific acceptance and
cross-platform CI remain required before release.


## Python build prerequisites

Install the Python build dependencies before building third-party libraries or running the build infrastructure:

```bash
python -m pip install -r requirements-build.txt
```

The requirements file is shared by local development, CI and release workflows. These build dependencies are separate from the external Python automation package's runtime dependencies.


## v0.1.8.32 forced native scene-cache experiment (reverted)

The temporary Coin selectable-subtree ON versus AUTO render-cache experiment was tested on the maintainer's Windows laptop with the real planar-mirror viewer fixture, 30 orbit frames and two repetitions for each size/shadow/policy combination. Mean of the two frame-time medians:

| Mirrors | Shadows | AUTO (ms) | ON (ms) |
| ---: | --- | ---: | ---: |
| 10000 | On | 16.57 | 129.67 |
| 10000 | Off | 16.61 | 16.61 |
| 70000 | On | 54.77 | 915.43 |
| 70000 | Off | 59.40 | 62.63 |

With shadows enabled, forcing caching was 7.8x and 16.7x slower. Without shadows there was no useful improvement; peak sampled private memory also increased. The temporary code, benchmark option and tooling changes were reversed by the maintainer. The normal Coin renderer and AUTO policy remain unchanged; no production hardware instancing or rendering speedup is claimed. Production instancing remains a later-cycle milestone requiring full-viewer, scientific, visual, interaction and portability acceptance.
