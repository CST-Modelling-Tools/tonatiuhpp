# Integrated Surface Power Analysis — first milestone

Status: the complete local Windows Release implementation, including scripting, passed 219/219 CTests (338.18 s), with zero production lambda-shaped candidates and all local tooling checks passed or expected privilege skips. The earlier pre-scripting candidate passed the independently audited canonical 500M exact-grid comparison against v0.1.8.29. The maintained performance verdict remains INCONCLUSIVE / UNSTABLE ENVIRONMENT, with the unresolved uncertainty explicitly accepted by the maintainer to proceed with integration. Hosted integration and versioned release acceptance remain pending.

## Physical contract

For a single prepared scene, sun position, DNI, aperture sampling grid, atmosphere, tracker policy, ray count and master seed, select one or more uniquely identified **oriented** shape occurrences (exact URL plus an explicit front or back incidence side). Each side is an independent optical surface. No whole-shape selection, implicit default, or combined result is permitted. For each selected side, count material interactions that actually occur after air transmission. The analog Monte Carlo material model already samples exactly one outcome:

- Absorption: a terminal surface event.
- Reflection: specular and diffuse events together.
- Transmission: a sampled material transmission event.

Incident count is the sum of the three outcome counts. Thus the same ray can contribute repeatedly to incident, reflected and transmitted counts, but it can be absorbed only once. An air-absorbed ray never counts as incident on the surface it would otherwise hit. The existing transparent-material placeholder is skipped by the kernel, not counted as transmission; selecting it produces zero interactions. Selection does not change the scene or propagation. Unhit selected sides remain in the result with zero counts.

With the existing equal-power ray normalization, input power is aperture area times DNI, and each ray represents input power divided by requested ray count. Multiply each count by power per ray to obtain watts. Per-oriented-surface incident power equals absorbed plus reflected plus transmitted power (up to floating-point rounding). The result contains no automatic aggregate across selected sides. Repeated interactions on one side contribute to its incident and continuation power; absorbed power cannot exceed system input. Each side’s absorbed fraction of input is its absorbed watts divided by input watts, when input is positive. No flux density or annual energy is implied.

## How to use — file-first CLI

Discover shape occurrence URLs without tracing:

```text
tonatiuhpp-cli list-surfaces --help
tonatiuhpp-cli list-surfaces examples/benchmarks/cylinder.tnhpp --output surfaces.json
```

The catalog is a new JSON file with `schema_version: 1`, the scene path and a list of `surface_url`, `occurrence_count`, `selectable`. It does not select anything. A repeated URL is ambiguous and has `selectable: false`; rename the scene occurrences to distinguish them before requesting analysis. A catalog lists geometric shape occurrences, including shapes that may not receive physical hits. Existing destinations are rejected.

Create a JSON job file, for example `job.json` in the repository root (or try `examples/benchmarks/surface_power_job.example.json` from a configured build checkout):

```json
{
  "schema_version": 1,
  "scene_file": "examples/benchmarks/cylinder.tnhpp",
  "rays": 20001,
  "seed": 123456789,
  "update_trackers": false,
  "surfaces": [
    {"surface_url": "//Node/Shape", "side": "front"},
    {"surface_url": "//Node/Shape", "side": "back"}
  ],
  "output_dir": "build/ispa-job-results"
}
```

```text
tonatiuhpp-cli surface-power --help
tonatiuhpp-cli surface-power job.json
```

Paths in the job are absolute or relative to the job file, not the current working directory. `rays` and `seed` accept exact decimal strings or nonnegative JSON integers within the safe integer range; rays must be positive and both must fit the current executable's supported range. `update_trackers` is optional (false when omitted). Unknown fields, invalid types, missing/duplicate sides, ambiguous or nonexistent URLs and empty selections are errors. No photon export is performed. Choose a result directory that does not exist and whose parent already exists. The CLI and GUI write three files after successful completion:

- `job.json`: the executed ISPA definition. File-backed jobs use schema v1 and record the saved scene reference and actual result directory; live-only GUI jobs use schema v2 as described below. Neither embeds the scene or its resources. For a file-backed CLI rerun, copy the file and change `output_dir` to a new location. The archived job reproduces ISPA alone if a direct `trace-scene` invocation additionally exported photons; the original photon-export flag remains in the result metadata.

- `surface-power.json`: authoritative scientific results (schema v2) with a `run` object containing scene provenance (including `execution_scene: "live" | "file"`), decimal ray/seed/chunk counts, tracker/export policy and performance metadata. The JSON is written last to mark successful delivery.
- `surface-power.csv`: readable table with one row per selected oriented surface, four exact integer counts, four numeric powers in watts, input power, power per ray and absorbed fraction of input (blank if input power is zero). Use the JSON as the authoritative source when importing large integer counts into a spreadsheet. No combined front/back row.

Only concise status/path messages appear in this mode. Error messages remain on stderr; failed traces publish no result. A file-write failure may leave an incomplete directory; do not treat it as a completed result without the authoritative JSON and successful exit status. Use a new destination for each job; previous results are never intentionally overwritten.

For direct invocations (existing automation remains compatible):

```text
tonatiuhpp-cli trace-scene --help
tonatiuhpp-cli trace-scene examples/benchmarks/cylinder.tnhpp --rays 20001 --seed 123456789 --no-export --surface-power //Node/Shape front --surface-power-output-dir build/ispa-direct-results
```

Omit `--surface-power-output-dir` to retain the original compact `surface_power: ` JSON line and normal trace progress. Omit all `--surface-power` options to retain legacy tracing. Repeat `--surface-power URL front|back` for distinct URL-side pairs; order is preserved. The file-based job supports large selections without operating-system command-line length limits. Ray counts retain the existing supported type.

JSON schema version 2 (breaking change to unpublished schema 1):
- `schema_version`
- `input_power_w`, `power_per_ray_w`
- `surfaces`: ordered array of `surface_url`, mandatory `side` (`front` or `back`), and the four count/power pairs
- No `total` field or whole-shape result.
- Count fields `incident_count`, `absorbed_count`, `reflected_count`, `transmitted_count` are decimal **strings** to preserve exact integer values; `incident_w`, `absorbed_w`, `reflected_w`, `transmitted_w` are numeric watts.

The existing stdout schema remains unchanged; only file mode adds the `run` metadata object, CSV and archived job. This is an initial versioned per-job directory, not a general archive format. No database, ZIP, JavaScript/Python facade, flux distribution or reflector-contribution analysis is introduced here.

## How to use — graphical interface

1. Open, create or edit a Tonatiuh++ scene, either interactively or through the Script Editor. There is no requirement to save it. ISPA analyzes the current scene in memory, including unsaved edits.
2. Select **Run > Integrated Surface Power Analysis...**, or click the sun-and-receiver icon on the Run toolbar (its tooltip identifies Integrated Surface Power Analysis). Flux Analysis instead produces a spatial flux distribution. The configuration window is modeless. Select one or more objects or groups in the existing 3D view or symbolic scene tree: ordinary click replaces the selection, Ctrl-click toggles an occurrence in either view, and Shift-click selects a range in the tree. Ctrl-drag in 3D continues rotating the camera. Then click **Add selected front sides** or **Add selected back sides**. Each selected group adds all unique descendant shapes of the requested incidence side; overlapping group/child selections are deduplicated. Both views share the same selection set. Single-object edit commands are disabled and guarded while multiple objects are selected; explicit-URL script operations are unchanged, while insertion into an implicitly selected parent requires an unambiguous parent. The selected-surface list contains only explicitly included URL/side pairs; repeat the action for other objects as needed. Repeat additions of an existing pair do nothing. Missing or ambiguous selected URLs are rejected rather than silently omitted.
3. Enter rays and an explicit seed. Optionally select **Update trackers before tracing**. The defaults are 20,001 rays, seed 123456789, and tracker updates off. This uses the same fixed default aperture grid and explicit seed as the CLI, regardless of the main GUI's ordinary Ray Tracing/Flux Analysis settings. With tracker updates off, the existing live tracker transforms are used. With updates on, the live trackers are updated before tracing. Photon export is disabled.
4. Use **Browse...** beside **Results location** to select an existing writable parent folder. This is a read-only display of the selected location, not the name of the experiment folder. Tonatiuh++ remembers it in its application settings across restarts. If it is unavailable, choose another location when prompted.
5. Optionally select **Save experiment as...** to write the current experiment parameters to a new JSON file, or **Open experiment...** to restore parameters for the current scene. File-referencing jobs must match the open scene path; live-only jobs restore settings onto the current scene when every selected URL is uniquely available. Opening an experiment restores its scientific inputs, not its old results destination; the GUI keeps the selected results parent. Saving a configuration is optional. Save-as never overwrites an existing file.
6. Click **Run analysis**. Each successful run automatically creates a uniquely named child folder under the results location containing `job.json`, `surface-power.json` and `surface-power.csv`. The progress dialog supports cancellation; only a successfully completed trace writes authoritative JSON. The resizable modeless window provides a compact screen-relative preferred size before native display, and retains user resizing while the experiment stays open. It does not force a second resize after showing. The **Last result** tab displays per-side and input powers in watts with two decimals and comma thousands grouping, and power per ray with four decimals; small positive values below the corresponding display precision use scientific notation. Hover over values for their full precision and over **Open results folder** for the complete output path. The file contents retain full scientific precision. Rays accept grouped or ungrouped positive integers; the seed remains an ungrouped identifier. Use **Open results folder** to view the delivered files.

**Exploring large results:** in Last result, click a column heading to sort ascending or descending. Power columns sort by the unrounded watt values, not the displayed text. Type a URL fragment or side into the filter to narrow the displayed rows; the match is literal and case-insensitive, and the count shows visible versus total oriented sides. Clear the filter to see every row, or click **Reset view** to clear filtering and result-row selection and restore the original result order. Select result rows (Ctrl-click for separate rows, Shift-click for a range) and click **Copy selected rows** to copy column headings and the selected rows in their current displayed order to the clipboard. The tab-separated text uses full-precision, locale-independent watt values, without thousands separators, for pasting into spreadsheets or text editors. The JSON/CSV remain authoritative, including event counts and metadata not shown in the table. Sorting, filtering and copying do not change the selected surfaces, experiment data or the JSON/CSV order. Every successful new run also resets the view.

**Selection responsiveness:** selecting or deselecting objects updates the selected set and editing safeguards immediately; the 3D highlight repaint is requested through SoQt's normal deferred redraw mechanism. This allows rapid symbolic or 3D selection operations to avoid a forced full-scene render in every selection callback. The next redraw uses the current selection, and explicit script rendering and screenshots remain synchronous. No kernel performance improvement is implied.

The dialog borrows the live document and its existing instance tree for both catalog discovery and shared `SimulationSession::prepareGui` execution. It does not save, reload, copy or rebuild the authored scene, or alter the project's search paths. It still updates analytical tree bounds, aperture sampling and acceleration structures as required for each trace. It does not use or reset the ordinary GUI photon buffer, export settings or flux-plot state. The configuration window is modeless; it keeps URL/side pairs, not scene pointers, and refreshes current scene provenance and validates all targets before saving or running. The progress dialog is application-modal during tracing; preparation and worker join are synchronous. Scene replacement or application close is refused while the operation is busy, and a new scene discards the old experiment window. Explicit tracker updates may change live transforms.

**Scene provenance and replay.** For a saved document not marked modified and without tracker occurrences, the GUI records the saved path as a schema-v1 file reference; the job can be run by the CLI after changing its output directory. This is a reference, not a byte-for-byte verification of live state against disk: the saved file, assets and live state must actually correspond to reproduce the experiment. No scene file or resource is read for that verification. For new unsaved scenes, modified saved scenes, missing original files and scenes containing trackers (which the GUI can update during load), the GUI conservatively writes a schema-v2 live-only job. Alongside the usual rays, seed, selected sides, tracker policy and output directory, it records:

```json
{
  "schema_version": 2,
  "scene_source": "in_memory",
  "scene_file": null,
  "source_scene_file": null,
  "cli_replayable": false
}
```

The example shows the provenance fields of an unsaved experiment; if the document has an original filename, `source_scene_file` records it for information only. The result's `run` object records the corresponding provenance. The CLI rejects live-only job descriptors before tracing. The GUI can reopen them to restore parameters onto the currently open scene, not to reconstruct a previous scene. Save the scene independently if exact future replay is required, then create an appropriate file-backed job. The scientific result schema and CSV columns are unchanged. Counts and absorbed fractions are available in the shared files. The GUI does not aggregate front and back. To change the next experiment after a run, click **Edit selection** in Last result. Highlight one or more included rows and click **Remove selected**, or click **Remove all** to clear the experiment. Add more surfaces through the existing scene selection. A renamed or removed target must be removed or reselected before another run. Closing and reopening the window for the same document retains the experiment; replacing the document discards it. Earlier files and the Last result table remain unchanged until another successful run delivers results to a fresh directory.

For a controlled manual check, open `examples/benchmarks/cylinder.tnhpp`, select `//Node/Shape` in the symbolic tree or 3D view, add its front and back sides using the two separate actions, use the defaults, choose a results location and run. The previously validated CLI job yielded 10,793 front and 28 back incident/absorbed interactions. Run again without changing the parent, then reopen the automatically archived job and select just the front side. Verify distinct folders and exact front-only results. Close and restart Tonatiuh++ to verify the parent is remembered. Test cancellation on a longer trace and verify that no authoritative result is delivered for an incomplete run. Copy the saved cylinder's archived job, change its output_dir to a new path and run it independently via the CLI. Next, double the cylinder scale without saving and verify the front absorbed power is approximately four times the original; no source file should change. Run the unsaved fixture `tests/scripts/script_surface_power_live.tnhpps` using the GUI Script Editor, then select `//Node/ScriptISPA/Receiver/Shape`, add front and back independently and run ISPA. Expect approximately 64 kW absorbed on the front and zero on the back. Repeat without saving, verify exact scientific results and confirm the live-only job is rejected by the CLI with a clear explanation.

## Local scientific validation

From the maintainer's existing Windows checkout and configured build directory:

```powershell
cmake --build build --config Release --parallel
ctest --test-dir build -C Release -R 'ScientificSurfacePower|ScientificSessionLifecycle|headless[.]integrated_surface_power|gui[.]native_interactive_surface_power' --output-on-failure
python scripts/audit_production_lambdas.py --root .
ctest --test-dir build -C Release --output-on-failure
```

The existing three scientific and one CLI regression are retained. The CLI regression covers file delivery, catalog discovery, help, archived job replay and invalid jobs. The new opt-in `gui.native_interactive_surface_power` regression opens the actual GUI, checks empty-selection rejection, saves and reloads a job, executes and repeats the analysis into distinct generated folders, compares displayed powers, exact JSON and CSV with an independent CLI replay of the archived job, then removes the back side and verifies an exact front-only rerun, complete removal, and rejection of an empty selection. It adds one side through the actual symbolic scene selection and the other through the existing Coin 3D picking callback (not coordinate-dependent mouse simulation). A fresh GUI process must restore the remembered parent using isolated test settings. Two additional controlled runs of the native regression use a modified unsaved cylinder and a new planar absorber created by the actual Script Editor without saving. They validate live-only metadata, exact repeated results and one-sided selections, approximate quadrupling of cylinder absorption under doubled dimensions, the independent 64 kW planar reference, no file serialization or modification, and CLI rejection of live-only jobs. A further selection-only Script Editor fixture contains 1024 uniquely named optical occurrences. The large-scene native regression drives symbolic Ctrl/Shift clicks and Coin occurrence-path toggles, verifying synchronized highlights, selection-based edit guards, reactivation for one selected row, explicit-URL editing and four independent ISPA targets. A separate two-absorber native process exercises center-targeted actual 3D Ctrl-click and plain click, including empty-space behavior, without repeatedly rendering the 1024 stress-fixture shapes. It also verifies recursive group additions, deduplication, 2048 independent oriented targets in a saved and reloaded job, rejection of stale URLs after renaming a group, bulk removal, and safe disposal of the experiment on scene replacement. No scientific trace of the overlapping stress geometry is performed. The installed-acceptance harness also includes this mode, with a 255-second outer budget (240-second build-tree CTest budget plus 15 seconds), or 735 seconds on macOS (720 plus 15). With native GUI acceptance enabled, expect 219 Windows / 218 Linux/macOS tests (standard 213 / 212), including the separate main-window placement regression. The scientific C++ regressions compare exact trajectories and terminal budgets from the same fixed chunk seeds with the analysis disabled and enabled; independent history-based counts by incidence side for zero-slope planar Fresnel reflections/transmissions and absorbing receiver with/without atmosphere; isolated front-only and back-only selections without history capture; GUI borrowed/headless owned results with filtered photon capture; duplicate oriented targets, ambiguous and nonexistent URLs, mandatory side, no combined output; repeated specular, diffuse and transmission events on separate sides; incomplete/cancelled/failed result suppression. Confirm all tests pass and review any inventory differences. The dependency-free tally is also suitable for a small native C++20 smoke test separate from the full Tonatiuh++ build.

## Local candidate acceptance

**2026-12-18 — local Windows Release, pre-scripting and pre-integration.** Candidate working tree based on `f3752e8944c86d24a150f84aeb2347da8d5f901c`; published baseline v0.1.8.29 at `732e7dc767fe52c885d74573cc586221b58fb15c`. The final integration-review changes affected CI configuration, test-wrapper timeout and documentation only, not the tested C++ build.

| Gate | Verdict and evidence |
| --- | --- |
| Complete Windows Release CTest | PASS — 219/219 (350.79 s) |
| Focused native GUI | PASS — ISPA 91.24 s, Undo/Redo 6.03 s, window placement 8.08 s |
| Inventory and Python tooling | PASS — 219 unique registrations, six native GUI; 58 passed, three documented Windows symlink-privilege skips |
| Production code and diff audit | PASS — zero lambda-shaped candidates in 453 files; complete temporary-index diff check and 53-file review |
| Canonical 500M execution and output integrity | PASS — maintainer console and independently audited uploaded JSON, binary and CSV |
| Previous-release exact grid identity | PASS — all 10,000 binary/CSV grid cells match the published v0.1.8.29 SHA-256 |
| Immutable historical reference integrity | Maintainer-reported PASS before and after the benchmark; historical exact-grid hash remains different for previously released physics changes |
| Controlled 70M timing | INCONCLUSIVE / UNSTABLE ENVIRONMENT; limitation explicitly accepted, not timing PASS |
| Hosted integration and versioned packaging | Pending; local validation does not establish hosted or installed acceptance |

### Pre-scripting canonical benchmark

The 500M run used seed 123456789, 16 workers, 50,000 chunks of 10,000 rays, no photon export, receiver side 1, 100 × 100 grid and bounds [-2, 2] × [-2, 2] m. Execution elapsed 97.714 s (5,116,974.026 rays/s). Both uploaded grids contain 10,000 finite nonnegative cells; the CSV values decode bitwise identically to the 80,000-byte little-endian binary grid. Its independently recomputed SHA-256 is `c92f5e2bd4ef664707dd7b135e20e283db7fcd0067b01c63a8ec65b57989adab`, identical to v0.1.8.29 and the earlier oriented candidate. Reported collected power 42.20696058499865 MW, peak 19.48813968933321 MW/m², mean 2.6379350365624195 MW/m² and minimum 0.07779745468364178 MW/m² agree with independent recomputation within floating-point rounding. The previous-release exact-grid match is not a PASS of the immutable older-reference exact-hash auditor; older historical power/peak differences remain the same as v0.1.8.29. Evidence directory: `TonatiuhPP-Scientific-Acceptance/ISPA-500M-20261218-222325-145` under the maintainer's home directory. The supplied console and three output files were audited; the local executable, configuration and source-provenance hashes were not independently recomputed here.

### Pre-scripting controlled previous-release comparison and maintainer decision

Separate Release builds on the same machine compared the published v0.1.8.29 source with the pre-scripting local candidate, 70,000,000 rays at fixed seed 123456789 and 16 workers, four warm-up pairs (eight runs) and two measured ABBA blocks (eight runs). The baseline executable was verified by the maintainer against SHA-256 `f88d08f5fc83d56d833a4a86ab181ba9caf8f3ccfc45b1fe633f1caa247d235e`. Exact scientific outputs matched within both versions and across versions. The harness reported −0.371% overall median time change and +0.480% paired time change; the two blocks were approximately +3.51% and −2.55%. The unchanged stability thresholds failed: baseline endpoint drift 3.26% > 3%, candidate pair drift 3.34% > 3%, candidate block mean spread 3.45% > 3%, and block-effect disagreement 6.06 percentage points > 2.00. Evidence directory: `TonatiuhPP-Performance-Comparisons/20261218-223927-119` (reported console; preserve report.md, report.json, metadata.json and runs.csv externally).

**Maintainer decision, 2026-12-18:** Option B, accept the unresolved timing-stability limitation and proceed without another timing experiment for this validated candidate. The formal verdict is **INCONCLUSIVE / UNSTABLE ENVIRONMENT**. There is no confirmed systematic slowdown, but neither a performance PASS nor proof of parity. This acceptance does not waive hosted integration, versioned release checks, or explicit authorization to publish.

### Complete local candidate, including scripting

**2026-12-19 — Windows Release.** Following scripting integration and correction of the shared test fixture (the overwrite-rejection request had omitted its existing output directory), both focused integration tests passed: headless 17.56 s, native GUI 92.80 s. All 22 focused scientific/scripting tests passed across the initial and corrected runs. The subsequent complete suite passed **219/219** in **338.18 s**, including 179 scientific and six native GUI tests. Native GUI, CLI and GUI/headless script tests establish exact repeated oriented results, analytic planar absorption, independent side selection, invalid-input rejection, exact scientific JSON parity on the live fixture and optional file delivery without saving the scene.

The maintainer's final audit scanned 453 production C/C++ files with zero lambda candidates; Python tooling ran 61 tests with 58 passes and three expected Windows symlink-privilege skips. Both working-tree and temporary-index diff whitespace checks passed. The submitted 58-file review patch (4,639 insertions, 244 deletions before this documentation closeout) was independently reconstructed; all 58 postimage Git blob prefixes matched, and reverse/reapply and strict whitespace checks passed. No source or test changes are made in this documentation closeout. The final 500M and reduced-ray timing evidence above predates the scripting extension, which does not alter scientific kernel code. The formal performance verdict remains inconclusive; hosted integration and the final versioned release gate remain to be completed.

### Hosted Cocoa scalability timeout

PR #77, CI run [50410405217](https://github.com/CST-Modelling-Tools/tonatiuhpp/actions/runs/50410405217), passed all 212 standard macOS CTests; the native ISPA acceptance passed the saved, modified, live-script and actual 3D-click scenarios, but the large-scene process timed out at 120 s. Its archived report records script completion at 96.72 s and the first symbolic press at 99.92 s. These checkpoints establish a timeout, not a diagnosis of a deadlock or an accepted scalability pass.

The proposed test-only correction reserves 585 s for the native Cocoa watchdog and 600 s for that large-scene subprocess, with 720 s for aggregate CTest and 735 s for installed acceptance. Other platforms retain the 110/120/240/255 s limits and other scenarios retain their existing budgets. All 1024 objects, 2048 distinct oriented targets, gestures, guarded editing, round-trip and stale-target assertions remain required. This is a bounded correctness test, not a rendering-throughput benchmark. The revised CI run [50417756585](https://github.com/CST-Modelling-Tools/tonatiuhpp/actions/runs/50417756585) again passed all 212 standard macOS CTests and the scientific/live-script and actual 3D-click scenarios, but timed out after 600 s in the large-scene case. Its report records completed symbolic presses taking 86.03, 84.06, 77.13 and 67.33 s, explicit URL edit/undo taking about 151.10 s, and successful Shift selection before the last Coin-path-toggle checkpoint at 558.15 s. This is demonstrated slow progress, not evidence of a fixed deadlock. The prior fixture placed all 1024 planar shapes at identical coordinates. MainWindow selection triggers synchronous 3D rendering, making coincident faces an unnecessary stress on the hosted renderer. The fixture now assigns and verifies distinct transforms on a 32 × 32 grid (3 m spacing for 1 m square absorbers) before inserting the scene in the GUI. No rendering is suppressed, no existing assertions are removed or relaxed, and the object counts and execution budgets are unchanged. The rendering-cost hypothesis and native Cocoa completion still require a fresh CI run.

## Scripting (GUI Script Editor and true-headless CLI)

Use the active scene, including a scene constructed or edited in the script. No saved scene is needed. The synchronous call returns the same schema-version-2 scientific object as the CLI: input power, power per ray and one row per explicitly selected URL/side pair.

```javascript
// If necessary, construct or load the scene before this call.
// tn.loadScene("my-scene.tnhpp");
var result = tn.runSurfacePowerAnalysis({
    rays: 1000000,
    seed: 123456789,
    updateTrackers: true,
    surfaces: [
        { surface_url: "//Node/Receiver/Shape", side: "front" }
    ],
    outputDir: "receiver-analysis-001"
});
print(result.surfaces[0].absorbed_w);
```

The `rays`, `seed` and nonempty `surfaces` array are required. Rays and seed accept exact integers or decimal strings within the same platform range as the CLI job. Each selected pair requires an explicit `front` or `back`; duplicates, missing/ambiguous URLs and invalid options raise script exceptions. No combined totals are produced. `updateTrackers` defaults to false. The default ISPA aperture grid and explicit seed are independent of ordinary script Run settings. Counts are decimal strings, powers are numbers in watts. The GUI reuses the live instance tree; headless execution prepares its tree from the active in-memory scene. Neither saves a scene or exports photons.

Omit `outputDir` for repeated in-memory calculations, such as optimization. When supplied, it must name a new directory under an existing parent. Relative paths resolve against the script's location. It produces `job.json`, `surface-power.json` and `surface-power.csv` using the shared result writer. These are live-scene descriptors and not independently CLI-replayable jobs, because the script may have changed the scene. The script itself can be rerun with the same inputs and a fresh output directory.

Run a saved script from PowerShell:

```powershell
.\build\bin\Release\tonatiuhpp-cli.exe run-script .\my-analysis.tnhpps
```

The native GUI and headless tests execute the same unsaved planar absorber script, require per-side normalization and exact repeats, verify rejected inputs and compare the resulting scientific JSON with interactive ISPA. The Windows Release scripting build and the complete revised native regression suite passed as recorded above; hosted cross-platform execution remains pending.

## Performance validation procedure

1. Build the accepted published v0.1.8.29 source and uncommitted candidate in separate Release directories with identical compiler, dependencies, configuration and machine settings. The local master baseline `f3752e8944c86d24a150f84aeb2347da8d5f901c` is documentation closeout; use the published source for release comparison. Follow [pre-commit performance gate](precommit-performance.md). Run the unchanged benchmark harness with 5M rays, two warmup pairs and at least two ABBA blocks, fixed seed 123456789, same worker counts and scene SHA-256. Repeat at 70M if stable and needed; exact scalar/grid equality is mandatory (no scientific-difference override).
2. Measure the opt-in overhead separately with the candidate CLI, same canonical heliostat-field scene, no photon export and no diagnostic environment variables. Example commands (use fresh log paths):

```powershell
$scene = '.\examples\benchmarks\benchmark_heliostat_field_v1.tnhpp'
$receiver = '//Node/Plant/ReceiverGroup/InputAperture/InputApertureRotationX/Shape'
$common = @('trace-scene', $scene, '--rays', '5000000', '--seed', '123456789', '--no-export')
& $cli @common
& $cli @common --surface-power $receiver front
```

After two warmup pairs, alternate disabled (A) and enabled (B) in at least two ABBA blocks. Record each run's exit status, elapsed_seconds, worker_count, chunk_count, and ray count; retain all logs and verify the enabled JSON is identical across runs. Compare a receiver-front-only selection and a multi-surface selection (e.g. receiver front plus `//Node/Plant/Tower/Shape front`); for broad selection use an appropriate smaller fixture or the shared API. Keep power settings, temperature/clock conditions and other workload unchanged. Use the same paired-time effect and stability checks as the existing harness: median block effect `100*(mean(B)/mean(A)-1)`, 3% drift/spread and 2 percentage-point block-effect agreement limits. Investigate reproducible disabled regressions and report enabled overhead separately by selection size. A noisy result is inconclusive, not a performance pass. No particular overhead threshold for enabled analysis has yet been approved.
3. Experiment C uses the actual surface-specific headless `tn.RunFluxAnalysis` backend, not the spatial-filter benchmark, because the latter can include other occurrences. The backend caps runs at 200,000 rays and updates trackers; use the same tracker setting and seed for direct ISPA. The maintainer's test recovered exactly 49,611 front-side hits and 48.701696799 MW with both methods (the raw TSV integral differs by 2.85 W due to rounding). Whole-process timings were inconclusive and cannot establish kernel overhead at 70M. The earlier whole-shape driver is superseded. The canonical 500M run on the oriented candidate before the CLI usability changes had the same `c92f5e2bd4ef664707dd7b135e20e283db7fcd0067b01c63a8ec65b57989adab` binary grid as v0.1.8.29. The subsequent final local 500M result is documented above. Preserve frozen references unchanged and obtain explicit maintainer release authorization.

## Engineering notes

Selection is resolved once in shared preparation. Worker-local integer counts are reduced only after full execution. The hot-loop observation is compile-time disabled for legacy runs; the enabled path does a read-only pointer lookup per physical material interaction, selects the existing incidence-side slot, and increments one counter only for a selected oriented occurrence. There is no per-ray history allocation or extra random draw for analysis. The existing ray loop remains authoritative. The C++ constructor has a trailing optional argument (existing source calls remain valid; rebuild against the changed kernel ABI).
