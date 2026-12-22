# Headless commands, scripting, and benchmark

Tonatiuh++ supports nonvisual operation through the permanent standalone `tonatiuhpp-cli` executable (`tonatiuhpp-cli.exe` on Windows). It shares one scientific kernel, simulation services, official plugins, and scripting implementation with `tonatiuhpp-gui`. The GUI no longer offers a `--headless` command path.

The CLI commands below are direct commands. There is no `--headless` prefix or old executable alias.

## Optional phase timing

Normal builds have `TONATIUHPP_ENABLE_PHASE_TIMING=OFF` (the default): the additional phase timers are removed at preprocessing time. For investigative profiling, configure a separate build directory with the same Release compiler, dependency and generator settings, adding `-DTONATIUHPP_ENABLE_PHASE_TIMING=ON`. Do not distribute that build or use it for release performance acceptance.

Run an ordinary bounded CLI command and redirect stderr independently of stdout, for example on PowerShell:

```powershell
.\build-profile\bin\Release\tonatiuhpp-cli.exe trace-scene .\examples\benchmarks\cylinder.tnhpp --rays 1000000 --seed 123456789 --no-export 2> phase-timing.txt
```

The diagnostic lines are `phase_timing: <phase> elapsed_ns=<integer>`. Convert nanoseconds to seconds by dividing by 1,000,000,000. Separate stderr files by process and workload; diagnostics are phase records, not a session database. Run metadata remains in the existing command output or result files. Shared instrumentation also covers interactive and scripted paths where those services are invoked; the GUI may not have an attached stderr stream, particularly on Windows. CLI profiling is the supported collection workflow.

| Phase | Boundary |
| --- | --- |
| scene_load | SceneLoader file read and scene validation (not process startup or script creation) |
| prepare_headless / prepare_gui | Entire session preparation, including the nested phases below |
| tracker_update / gui_scene_sync | Optional headless tracker update or GUI synchronization callback |
| instance_tree_build | Newly built headless instance tree; absent on borrowed trees |
| instance_transforms | Shared instance world-transform/bounds update |
| sun_aperture | Aperture sizing, sampling and sun transform |
| bvh_build | Spatial acceleration index construction |
| surface_power_selection | Optional oriented target resolution |
| worker_setup | Executor setup and task creation before submission |
| trace_worker_window | First submission through the last worker completing, including scheduling, callbacks and in-loop photon export |
| worker_result_reduction | Execution result/worker-slot reduction after the future has finished |
| session_finalize | Session integrity checks and final scientific result assembly |
| benchmark_grid_reduce / flux_grid_compute | Benchmark grid reduction or shared Flux Analysis binning/area calculation |
| benchmark_csv_write / benchmark_binary_write / benchmark_json_write / surface_power_write / flux_tsv_write | Invoked result serializers and writes |

Not all phases occur on all paths. The prepare totals overlap their nested phases and must not be added to them. These are elapsed wall times, not summed CPU times. In-loop photon writing is included in the worker interval; final photon-buffer flushing, process startup, GUI drawing, reference comparison and uninstrumented work are not separately measured. Timing records may be emitted for failed or cancelled operations; verify the process status and scientific results before interpreting them. Diagnostic output can itself affect timings in a profiling build. Use the existing normal-build timing and acceptance harness for formal comparisons.

## Commands

```text
tonatiuhpp-cli --help
tonatiuhpp-cli validate-scene examples/benchmarks/cylinder.tnhpp
tonatiuhpp-cli trace-scene examples/benchmarks/cylinder.tnhpp --rays 10000 --seed 123456789 --no-export
tonatiuhpp-cli trace-scene --help
tonatiuhpp-cli list-surfaces examples/benchmarks/cylinder.tnhpp --output surfaces.json
tonatiuhpp-cli surface-power job.json
tonatiuhpp-cli benchmark examples/benchmarks/benchmark_config_v2.example.json
tonatiuhpp-cli run-script path/to/script.tnhpps
```

**Do not run the provided v2 benchmark configuration casually:** it specifies 500,000,000 rays. See [Scientific validation](scientific-validation.md) for smaller routine checks and an explicitly controlled full-scale run.

The CLI reports successful completion or an error through its exit status; argument errors return code `2`. The standalone CLI requires its common runtime dependencies and official plugins.

## Scene tracing and File export

`trace-scene` requires a scene file, `--rays N`, `--seed S`, and exactly one of `--no-export` or `--photon-export-dir DIR`.

No-export example:

```text
tonatiuhpp-cli trace-scene examples/benchmarks/cylinder.tnhpp --rays 2048 --seed 123456789 --no-export
```

File export example (create a fresh **empty absolute** directory first):

```text
tonatiuhpp-cli trace-scene examples/benchmarks/cylinder.tnhpp --rays 2048 --seed 123456789 --photon-export-dir C:/TonatiuhTemp/PhotonOutput --photon-file-name RunA --photon-file-size -1
```

Optional File-export switches are `--photon-file-name NAME`, `--photon-file-size N` (`-1` selects one file), and repeatable `--photon-surface URL` for surface selection. Direct File export has **no artificial 10-million-ray total limit**. It can process large runs while flushing photon records in bounded batches to disk. The requested ray count must fit the supported ray-count type, and the filesystem must have enough capacity; write failures remain fatal. `--photon-file-size N` controls photons **per output segment**, not the total number of photons allowed. The exporter still rejects conflicting options and unsafe output destinations. File-export and no-export modes are mutually exclusive.

The `--update-trackers` option is explicit: it applies GUI-like tracker updates in `trace-scene`. Do not assume an omitted option has the same effective tracker behavior for every scene.

For reproducibility, compare scientific hit/history signatures and canonical photon records, not file write order or parallel photon IDs.

## Integrated Surface Power Analysis (local candidate)

Prefer `list-surfaces SCENE --output FILE` for discovery, then `surface-power JOB.json` for a file-based job. It writes `job.json`, `surface-power.json` and `surface-power.csv` to a new result directory, with concise console status. See the [complete job schema, example and GUI workflow](integrated-surface-power.md). The GUI can save the same job format; use a fresh output directory for each CLI rerun. Command-specific `--help` is available for all three commands.

For existing automation, repeat `--surface-power URL front|back` for each desired oriented shape occurrence, independently of photon export. For example:

```text
tonatiuhpp-cli trace-scene examples/benchmarks/cylinder.tnhpp --rays 20001 --seed 123456789 --no-export --surface-power //Node/Shape front
```

Without `--surface-power-output-dir DIR`, successful execution emits the unchanged versioned JSON object on the `surface_power: ` line. With that option, the same core data plus run metadata, a CSV view and the executed ISPA job definition are delivered to a new directory instead. It contains per-oriented-surface incident, absorbed, reflected and transmitted power in watts, exact decimal count strings, and aperture input power. Schema v2 requires an explicit `side` for every row and has no aggregate `total`. No photons or flux grid are required. See [Integrated Surface Power Analysis](integrated-surface-power.md) for semantics, constraints and performance validation.

## Headless scripts

Use:

```text
tonatiuhpp-cli run-script path/to/script.tnhpps
```

The shared `ScriptHost` supplies JavaScript execution and script-relative paths. The basic nonvisual API includes:

```javascript
print(value);
tn.writeJson(path, value);
tn.validateScene(path);
tn.runBenchmark(path);
tn.traceScene({ scene: scenePath, rays: 2048, seed: 123456789, noExport: true });
```

`tonatiuh` is also an alias for the script API. The file-based `tn.traceScene` form shown above **does not support photon File export**; use the direct CLI File option or the separately tested domain Run/export scripting APIs as appropriate. Scripts can also use an asynchronous no-export `tn.startTrace` / `tn.cancelTrace` / `tn.finishTrace` session when the script host exposes that API. Finish or cancel active sessions to release resources.

The graphical Script Editor additionally provides presentation-only capabilities; UI actions, dialogs and widgets cannot be assumed to work in a true-headless process. The source and tests under `tests/scripts/` define which advanced script operations have verified coverage. Do not assume that every bundled historical example is headless-compatible.

For integrated surface power on the active script scene (including unsaved construction or edits), use `tn.runSurfacePowerAnalysis({ rays, seed, surfaces: [{ surface_url, side }], updateTrackers: false })`. It returns oriented schema v2 scientific results. An optional `outputDir` writes the standard job, JSON and CSV files in a new directory without saving the scene. See the [ISPA scripting contract and example](integrated-surface-power.md#scripting-gui-script-editor-and-true-headless-cli). For other automation, prefer script-written JSON output via `tn.writeJson(...)`. Elapsed time and rays per second are useful measurements, not deterministic scientific results.

## Flux benchmark configuration

The benchmark command reads a JSON configuration, validates the scene, traces rays without photon export, and writes scalar statistics and optionally a CSV and binary receiver flux map.

- Machine-readable configuration: [benchmark configuration schema](benchmark_config_schema_v1.json).
- Current reference configuration: `examples/benchmarks/benchmark_config_v2.example.json`.
- Immutable scientific reference: `examples/benchmarks/benchmark_reference_500M_v2.json`, with corresponding binary and CSV grids.
- The execution identifier remains `"benchmark": "benchmark_v1"`; the `v2` filename identifies the frozen scientific reference, not another simulation algorithm.

The benchmark output includes `total_power_mw`, minimum/average/maximum flux in `MW/m2`, `flux_grid_sha256`, `worker_count`, `chunk_count`, `chunk_size`, and timing fields. `worker_count` is runtime metadata. The ray tracer uses fixed 10,000-ray chunks, with deterministic random streams associated with chunk identity; `worker_count` and `chunk_size` are not supported user-configurable benchmark inputs.

### Binary and CSV grid format

The optional binary flux grid consists of row-major, little-endian IEEE-754 64-bit floating-point values (no header), with dimensions from `target_grid.width` and `target_grid.height`. Units are `MW/m2`. Its SHA-256 is stored in `flux_grid_sha256`. The optional CSV grid contains the same values in row-major order. An output file's byte order and all 64-bit values must be preserved when comparing exact grid hashes.

A reference JSON can provide expected scalar values, tolerances, flux-grid files, and an exact grid hash. The canonical 500-million-ray benchmark requires an **exact binary-grid SHA-256 match**, in addition to total-power and peak-flux checks. Across different operating systems, floating-point results are not generally guaranteed to be byte-identical; use the documented scientific tolerances rather than asserting universal cross-platform hash identity.


## Updating an installer-based Tonatiuh++ installation

Both `tonatiuhpp-gui` (Help > Updates) and `tonatiuhpp-cli` use the same
Qt Installer Framework MaintenanceTool and update the **same full installation**:
GUI, CLI, libraries, plugins, and packaged resources. The CLI commands are:

```text
tonatiuhpp-cli check-updates
tonatiuhpp-cli update
```

`check-updates` exit status: `0` means no update; `10` means an update is
available; `1` means the check failed or MaintenanceTool is unavailable;
`2` means invalid CLI arguments. An update check has a 60-second deadline.
`update` first checks for an available update, then launches the interactive
MaintenanceTool (exit `0` means launched or no update, **not** that installation
completed). No updates are applied implicitly during simulation or scripting.
Close other running Tonatiuh++ processes before completing updates, then
restart manually. The `update` command requires an interactive desktop.

Build-tree executables and extracted archives have no installer-managed
MaintenanceTool and therefore cannot self-update. This command never updates a
Git checkout, source tree, or standalone Python environment.
