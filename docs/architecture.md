# Current Tonatiuh++ architecture

## Current architecture — v0.2.0.0 native application

The active CMake graph builds `TonatiuhppLibraries` (Qt/Eigen scientific geometry, materials, trackers, project interpretation and prepared simulation), `TonatiuhNativeApplication` (shared scientific session, CLI/script and result services), `tonatiuhpp-cli` and `tonatiuhpp-gui` (Qt Widgets). The GUI uses the separate Filament C ABI bridge for GPU presentation; the optical model and the ray tracer do not use GPU render geometry or shadows. The native document is the authoritative authored state, with validated transactional editing, automatic tracker placement updates and one scientific execution implementation. A headless configuration does not require Filament.

Coin3D and SoQt are not production dependencies. Legacy ASCII project interpretation does not require their libraries. The former third-party source bootstrap is retired; use [developer setup](developer-setup.md). Arbitrary legacy binary plugins and some specialized workflows are not supported; consult [GUI functionality parity](gui-functionality-parity.md) and the [accepted release evidence](release-acceptance-v0.2.0.0.md). Filament v1.82.0 and Qt 6.10.1 are the tested release kits. M4 is closed with reviewed scientific differences and an explicit performance uncertainty decision; publication is separate.

## Historical architecture and migration records

The sections below describe intermediate and previous-release implementations, not the current dependency graph or active target list. Their recorded conclusions and evidence remain historical.


## Optional relocatable Filament viewport (M3.7 candidate)

The native GUI may stage the separate C ABI v5 bridge and its five precompiled
materials beside the executable in a private `filament/` directory. They
are located relative to the application, not the current directory or a
developer's SDK. The scientific CLI, model, physical propagation and photon
export do not depend on the bridge. Filament is the automatic startup candidate on supported native platforms with
a configured runtime, with a remembered user choice and Coin3D fallback. Windows
local acceptance passed; final cross-platform release acceptance remains pending. The approved Linux build and
release baseline is Ubuntu 26.04 LTS; older Linux distribution compatibility
is not guaranteed. The candidate release workflow builds and stages the
standalone ABI module, matching materials and redistribution notices on all
three desktop targets; the installed CLI and scientific kernel remain
independent of Filament. Sky and atmospheric haze are independent visual-only controls through ABI v5; the scientific World Air transmission model and saved project schema remain unchanged. See the
[renderer deployment instructions](../experiments/renderer/README.md).


## Scientific architecture independence (M4)

The M3 renderer boundary is presentation-only; the current scientific scene,
optical class fields and legacy document services still depend on Coin. M4
will retain the existing numerical algorithms and migrate their data and
ownership boundaries. See the [audited dependency inventory and migration
plan](scientific-coin-independence.md). M4.1 extracts the existing solar aperture rasterization and sampling into
`PreparedSunAperture` in the numerical library. The Coin adapter resolves
authored analytical bounds; the prepared trace owns the aperture, Sun
transform and irradiance. The same numerical library can be built with
`TONATIUHPP_NUMERICAL_ONLY=ON` (Qt Core/Gui and Eigen; no Coin or SoQt).
M4.1 local Windows acceptance is complete (234/234 full regression and
exact before/after signatures and histories). M4.2.1 extracts atmospheric
transmission and solar direction distributions, including active plugins.
The same prepared context owns the neutral models consumed by workers;
the legacy nodes retain authored fields and notifications. M4.2.1 local
Windows acceptance is complete (all native tests and exact comparisons).
M4.2.2 moves material interactions into the numerical library, with one
immutable model per authored material shared across BVH occurrences.
The same nonvirtual roulette contract governs all models; transparent
surfaces remain excluded during physical traversal. M4.2.2 local Windows acceptance is complete
(234/234 native CTests and all 12 exact scientific comparisons).
M4.2.3 moves scientific surface/profile algorithms and shared triangle BVH
into the same numerical library. Prepared scene leaves borrow immutable
geometry; authored identity and transform preparation still use Coin.
Mesh/function generation and display construction remain in authored adapters.
M4.2.3 local Windows acceptance is complete (234/234 native CTests,
independent numerical CTest and all 24 exact scientific comparisons).
Authored scene and document migration remain open; authored mesh generation
still relies on legacy sensor notifications.
M4.2.4 extracts one- and two-axis tracking calculations and armature geometry
into the same numerical library. Solver values have no authored-node pointer;
the two-axis drive variant uses the same solver. Target fields, notification,
enabled/update policy, child transforms and display-only drive meshes remain
owned by the Coin adapters. M4.2.4 local native acceptance passed (234/234 CTests and eight exact scientific comparisons). M4.2 is locally closed; M4.3 will decouple the scientific scene and propagation boundary.

M4.3 moves the existing BVH and single propagation implementation
into `TonatiuhppLibraries` as `PreparedScene` and `ScientificRayTracer`.
Prepared occurrences carry independent transforms and shared immutable
scientific resources. The numerical tracer uses occurrence IDs for hits,
histories, photon paths and interaction events; the native adapters map those
IDs to the legacy authored instances for existing GUI, CLI and output services.
The library can execute a prepared simulation without Coin; ordinary project
loading and preparation still use the authored Coin model. Windows local
acceptance passed (independent numerical CTest, numerical DLL direct-import
inspection, 13 scientific comparisons, exact field flux grid and 234 native
CTests). Cross-platform verification remains pending.


M4.4.1 introduces `ScientificLayout`, a transient typed occurrence hierarchy
in the numerical library. The layout resolves placement and bounds, selects
solar-aperture occurrences and supplies ordered leaves to the same prepared
scene. A narrow Coin compatibility adapter extracts the legacy fields and
projects placement back onto existing instance identities. It is not a second
editable document, nor a new mathematical library. The persistent model,
normal project I/O, tracker mutation, scripts and plugin registration still
require migration. M4.4.1 local scientific acceptance passed (16 exact
scientific comparisons, identical field flux grid and all 234 native CTests).
The observed benchmark variation is documented in PROJECT_STATUS.md; final
performance and cross-platform acceptance remain pending.

M4.4.2 introduces the independently owned in-memory `ScientificDocument`
and `ScientificWorld`. Native clients can construct or replace typed
hierarchy and immutable optical resources, edit local placement and world
inputs, and prepare the same BVH, aperture and tracer without Coin. The
existing GUI/CLI legacy adapters populate this document for simulation;
the prepared illumination value owns the numerical solar and atmospheric
resources and the source geometry. Aperture sizing is shared with the legacy
SunKit, and its exact historically rounded launch transform is preserved.
The prepared scene and illumination remain independent of subsequent native
document edits. The authored GUI tree and project persistence are still
legacy Coin boundaries; no parallel editable GUI model is maintained.
M4.4.2 local scientific acceptance passed (20 exact scientific comparisons,
identical field flux grid and all 234 native CTests). The observed benchmark
variation is documented in PROJECT_STATUS.md; final performance and
cross-platform acceptance remain pending.

M4.4.3 adds a neutral, lossless `ProjectDocument` for the existing Inventor
ASCII authored file syntax. It owns source bytes and a structural block index,
independently of Coin. Native consumers can read, replace a complete block,
and atomically write without losing unknown fields or reformatting values.
The normal application and script save paths share one file publication
service; Coin still serializes its authored nodes to compatibility ASCII and
performs semantic loading. The existing GUI editor, plugin registration,
tracking mutation and conversion of persisted authored fields into typed
scientific resources are not yet Coin-free. No new file format is required.
M4.4.3 local scientific acceptance passed (26 exact scientific comparisons,
including actual shared-node and tracker project save/reload, identical field
flux grid and all 234 native CTests). The observed benchmark variation is
documented in PROJECT_STATUS.md; final performance and cross-platform
acceptance remain pending. M4.4.4 targets independent interpretation of
persisted scientific fields.

M4.4.4 introduces `ScientificProjectReader`, a typed interpreter of the
supported existing ASCII project subset. It builds independently owned
`ScientificDocument` resources, retaining shared resource identity and
distinct occurrences, with analytical bounds and the same numerical
implementations. Unsupported scientific fields or ambiguous references
fail explicitly. A caller must explicitly permit stored tracker
placements; no active aiming is performed by this reader. The default
GUI/CLI loading path remains unchanged. Native double-precision placement
and sun frames are compared to legacy float-derived frames using physical
tolerances, while the established compatibility path must still pass exact
before/after comparisons. Full native plugin/asset interpretation, tracking
orchestration and editable application adoption remain open.
Local M4.4.4 scientific acceptance passed: independent reader validation,
26 exact compatibility-path comparisons, identical field flux grid and
235 native CTests. The legacy-path benchmark variation is documented in
PROJECT_STATUS.md. Direct receiver-specific native-path equivalence, final
performance and cross-platform acceptance remain pending. M4.4.5 targets
independent tracker interpretation and orchestration.

M4.4.5 extends `ScientificProjectReader` with an explicit active-tracking
policy. The independent `ScientificDocument` retains typed tracker inputs
and applies the existing one- and two-axis solvers in authored traversal
order. It preserves joint scale and the legacy target-angle storage
precision, honors tracker and sun enable flags, and updates placements
transactionally. A caller may change the solar frame and explicitly
recalculate; a stored-only import cannot accidentally request active
tracking. The scientific parts of the driven two-axis model use the same
solver; hidden drive presentation meshes remain outside the scientific
hierarchy. Unsupported shared mutable references or ambiguous tracker
bindings fail explicitly. The existing GUI/CLI loading path is unchanged.
Windows local M4.4.5 acceptance passed: independent numerical build and
tracking checks, direct native/legacy receiver comparisons, 26 exact
compatibility-path scientific comparisons, identical field flux grid and
236 native CTests. The legacy-path performance variation is documented in
PROJECT_STATUS.md. Native receiver flux-grid equivalence, consolidated
performance assessment and cross-platform verification remain pending. The target application architecture has one authoritative
scientific document and one tracking update. Filament consumes the resulting
placements and display geometry, not an independently recalculated optical
scene. Numerical acceleration structures and display meshes remain separate
representations of the same authored state. M4.4.6 integrates a shared
resolved ScientificDocument revision into the production editor occurrence
tree: light preview, GUI ray preparation and embedded Filament share the
same placements and analytical bounds. A revision is invalidated on
authored layout notifications, topology changes and renaming. Tracker
solutions are reused for unchanged automatic Sun notifications; explicit
updates preserve the legacy solver and field projection. The prepared
scientific BVH and renderer payload are separate immutable consumers.
The editable scene, interactive field/factory adapter and ordinary CLI
project import remain Coin-backed. Coin-related compatibility/regression
tests remain relevant until their production paths are retired.
Windows local M4.4.6 acceptance passed: 237 native CTests, 26 exact
scientific comparisons, exact reduced-ray field flux grid and visual
validation of edits, tracking, ray presentation, renderer switching and
the actual large field. The compatibility-path timing variation is
documented in PROJECT_STATUS.md; consolidated performance, remaining
Coin dependency closure and cross-platform verification remain pending.

M4.4.7 moves the existing parallel chunk executor to TonatiuhppLibraries.
Both the compatibility session and a prepared native document use the
same Qt Core worker pool, fixed chunk seeds and terminal accounting.
The compatibility adapter still maps occurrence identities, photon
exports and oriented surface selections. The native entry supports
non-recording execution without Coin; ordinary CLI loading remains
Coin-backed. Windows local M4.4.7 acceptance passed (independent
numerical validation, 237 native CTests, 26 exact scientific comparisons
and exact reduced-ray field flux grid). The measured compatibility-path
performance variation is documented in PROJECT_STATUS.md. M4.4.8 targets
ordinary CLI integration; consolidated performance, cross-platform and
remaining dependency closure gates stay open.

## Production and assessment boundary (v0.1.8.33 candidate)

The production GUI, CLI and official plugins do not contain the native GUI acceptance driver, internal profiling instrumentation, test signature serializers or synthetic photon-export fault switches. Independent test executables under `tests/` use the shared scientific services and the same GUI source files; neither is installed. Exact scientific signatures are recorded in the bounded `tonatiuhpp_trace_harness`, and the ordinary CLI is independently checked through its public photon exports. The optional `tonatiuhpp-gui-acceptance` host links QtTest and the external automation; the installed GUI does not. Renderer feature options are independent of BUILD_TESTING. Public scientific and benchmarking interfaces remain available.

## Purpose and entry points

Tonatiuh++ provides interactive concentrated-solar-power ray tracing, scientific scene plugins, scripting, photon File export, and nonvisual automation. The current implementation shares its scientific engine among the graphical application and headless clients.

The permanent application entry points are:

- `tonatiuhpp-gui` (Windows: `tonatiuhpp-gui.exe`): the Qt Widgets/SoQt interactive application.
- `tonatiuhpp-cli` (Windows: `tonatiuhpp-cli.exe`): the QCoreApplication-only command-line client; use `tonatiuhpp-cli --help`, `validate-scene`, `trace-scene`, `list-surfaces`, `surface-power`, `run-script`, or `benchmark` directly, without `--headless`.

Both reuse the same physical scientific kernel, compiled services, and official plugins. The retired public executable names have no compatibility aliases.

### Desktop document entry points (v0.1.8.32 candidate)

Desktop integration is presentation and installer functionality only. Windows file association and capability registration use individual reversible IFW GlobalConfig operations rather than RegisterFileType, which loses custom ProgIDs during persisted undo in IFW 4.7. Existing ProgIDs, registry scope, and UserChoice are preserved; association change notifications are best-effort. The GUI classifies project and script suffixes case-insensitively. Linux IFW uses a reversible per-user XDG registration helper and stable MIME names; each installation has a distinct desktop entry and MIME definition keyed by installation path. macOS declares document types and icon resources in the app bundle, and queues local QFileOpenEvents. Startup can reuse the first window; subsequent native desktop events launch independent GUI processes using the same positional-file path as Windows/Linux, so an active simulation or script cannot have its scene silently replaced by Finder. Explicit legacy GUI script execution with `-i` and true-headless CLI entry points retain their previous semantics. No scientific kernel or ray-tracing path changes. See [desktop integration](desktop-integration.md).

## Build targets and dependencies

| Target | Current responsibility |
| --- | --- |
| `TonatiuhppKernel` | Scientific and optical scene/ray-tracing types and algorithms; legacy Coin fields |
| `TonatiuhppLibraries` | Coin-independent numerical support, solar aperture, atmosphere, solar distributions and optical materials |
| `TonatiuhSimulation` | Shared preparation, execution, and simulation-session services |
| `TonatiuhScriptRuntime` | GUI-independent script execution and shared runtime services |
| `TonatiuhScripting` | Shared scene/document and scripting services |
| `TonatiuhppGuiPresentation` | GUI-only widgets, visualization, and presentation support |

Build entry point: `source/CMakeLists.txt`; individual target declarations live in `source/kernel/CMakeLists.txt`, `source/libraries/CMakeLists.txt`, and `source/application/CMakeLists.txt`.

The nonvisual library and official plugin dependency boundaries prohibit `Qt6::Widgets`, `SoQt`, and `Qt6::PrintSupport` in the guarded core linkage. `Qt6::Gui` remains an intentional dependency for a few shared data types; *GUI-independent* does not mean *free of every Qt GUI module*.

## Scope boundary: optical simulation versus solar-resource analysis

Tonatiuh++ keeps optical scene construction, ray tracing, sunshape modeling, the existing solar-position calculator, scripting and optical-result export in its active application. The calculator and scene services use `source/libraries/sun`, which is preserved. The historical `source/SunPath` library (solar-resource sampling and weighted sun directions) and disconnected `source/application/WeatherView` interface were removed from the active repository as out-of-scope for the focused optical simulator. Their implementations remain available through Git history; meteorological-year processing and annual energy-weighted performance workflows belong in specialized tools that drive the existing GUI/CLI/script simulation interfaces rather than in Tonatiuh++ itself.

## Simulation and scripting

GUI Run/Flux Analysis, headless scene tracing, benchmark execution, and scripts use shared preparation, ray propagation, and simulation services. `RayTraceExecutor` handles the tracing work. The architecture retains one scientific kernel and shared photon handling rather than duplicating calculation algorithms across interfaces.

`ScriptHost` supplies a shared `QJSEngine` and script-local file resolution. The graphical Script Editor and headless scripts provide different presentation capabilities while reusing scientific services. GUI-specific operations (windows, dialogs, screenshots, or widget access) are not available in true-headless mode. See [Headless commands and benchmark](headless-benchmark.md).

For reproducible simulation, preserve the current seed, scene, tracker policy, aperture/energy normalization, worker/chunk semantics, scientific plugin identity, and photon format unless a change has a separately reviewed scientific justification.

### GUI startup window placement (merged)

MainWindow validates the persisted normal client rectangle against individual active screens' available working areas before restoring its maximized preference. The screen with the largest overlap is preferred; if the saved rectangle is completely off-screen, the primary screen is used. Oversized or clipped rectangles are fitted within that screen with space for window decorations. Existing settings remain compatible; closing a maximized window persists its normal geometry rather than its maximized bounds. The change is GUI-only and does not change script or CLI simulation behavior.

### Shared GUI selection (merged)

The symbolic layout tree uses Qt extended row selection. MainWindow treats the selected rows, never a possibly deselected current index, as the authoritative set and synchronizes Coin highlight paths in one update. Shared Coin nodes are resolved by occurrence path rather than arbitrary first occurrence. Normal 3D picking uses the existing Coin callback; Ctrl-click and plain click from a multiple selection use an explicit viewer-camera ray pick, preserving Ctrl-drag navigation and intercepting multi-object left gestures before single-object draggers can run. Single-object edit actions, parameter controls, tree drag/drop and rename are guarded against ambiguous selections both in presentation and execution. Explicit URL-based script operations retain their independent targets; implicit script insertion requires a unique selected parent (or the existing empty-selection layout fallback). The world settings panel remains independent of layout selection. ISPA receives the entire selected occurrence set and deduplicates oriented descendant surfaces.

The locally regression-validated selection-redraw implementation separates immediate selection synchronization from repaint scheduling. `MainWindow::refreshSceneSelection` still updates the authoritative Qt selection, editing guards and Coin highlight paths before returning. It then invokes `GraphicView::requestSelectionRedraw`, using the existing SoQt deferred redraw scheduler rather than a synchronous full-scene render. Multiple requests can be combined by the viewer; no scene pointers or selection operations are queued, auto-redraw remains enabled as before, and explicit rendering for scripts, screenshots and navigation is unchanged.

### Integrated Surface Power Analysis (merged)

The optional `SimulationConfig::surfacePowerTargets` identifies selected canonical shape occurrences and explicit incidence sides in both preparation adapters. Preparation resolves exact URLs once into an immutable pointer lookup with separate front/back index slots. `RayTracer` observes the existing categorical material interaction after atmospheric survival, independent of photon recording, history and export filters. A compile-time observation policy selected once per chunk removes the per-hit tally check entirely when disabled. Each long-lived worker accumulates integer outcome counts in its own dense vector, with one reduction after successful worker completion; no per-ray storage, mutex, atomic increment or extra random draw is introduced by this analysis. `SimulationSession` exposes only completed per-oriented-surface counts, never a combined front/back result, normalized via the existing power-per-ray value. The CLI supports the repeatable `--surface-power URL front|back` option and a file-first `surface-power JOB.json` adapter. Both use the same session. `SurfacePowerFiles` in widget-free `TonatiuhSimulation` owns the shared file-job parser, canonical surface catalog and job/JSON/CSV serialization. `list-surfaces` builds the existing canonical layout tree without tracing and reports ambiguous exact URLs rather than silently choosing one. The local modeless GUI dialog under Run uses the MainWindow selection model already shared by the symbolic and 3D views. Explicit front/back group actions resolve selected subtrees against the canonical catalog and deduplicate URL/side pairs; only included oriented surfaces occupy list rows. It retains no borrowed scene pointers between events, rejects stale targets in the current scene and discards the experiment when the document is replaced. During tracing the progress dialog is application-modal and workers join synchronously. The adapter borrows the active document and existing instance tree, including unsaved/script-generated geometry. It uses `SimulationSession::prepareGui`, the existing progress boundary and no photon buffer; no scene serialization, reload or separate authored-tree build is required, and no second optical implementation is linked. Shared preparation still refreshes transforms, aperture and BVH; the optional tracker update acts on the live scene. File-backed CLI jobs retain schema v1; live-only GUI job descriptors (schema v2) identify unarchived state, can restore parameters in the GUI and are rejected by the CLI. Result metadata identifies live or file execution; saved-file references do not establish exact live/disk identity. GUI results-parent preferences and automatic unique folder naming remain presentation concerns; the shared writer archives the job and CSV before publishing the authoritative scientific JSON. Delivery occurs only after successful tracing and does not change scientific calculations. The shared widget-free `ScriptSceneServices::runSurfacePowerAnalysis` exposes the same synchronous session to the GUI Script Editor and true-headless script hosts through `tn.runSurfacePowerAnalysis(options)`. The script options reuse the file-job scientific parameter parser; the GUI borrows its active instance tree and headless prepares its in-memory scene. Both return the versioned scientific result and optionally use the common result writer with live-only job provenance. No scene save, photon export or new propagation algorithm is needed. See [scope and validation](integrated-surface-power.md); broader experiment archives remain deferred.

The locally regression-validated ISPA result presentation separates the completed-result snapshot from dialog orchestration. `SurfacePowerResultsModel` consumes the existing canonical scientific JSON projection and retains typed watts, occurrence URLs and independent sides; formatting and exact tooltips are presentation roles. `SurfacePowerResultsProxy` sorts and filters view rows without mutating source rows, scene selection or the shared file result. The model contains no scene pointers or scientific algorithms. Only the Last result table changes; the selected-sides table and live-scene execution contract are unchanged. The Run toolbar and menu share one QAction and one dialog entry point. Copying selected result rows serializes the existing view-model roles in current display order, using locale-independent exact values; Reset view clears presentation filtering, sorting and result-row selection without invoking a simulation or modifying archived data.

## Aperture lifetime and native flux statistics (local candidate)

Repeated aperture preparation now uses a stack-owned raster with its painter destroyed first; the unused integer matrix is removed. Raster operations, sampled cells and normalization remain unchanged.

`FluxGridComputation` retains the established side-filtered photon binning and cell-area calculation (`ShapeRT::findArea`, a two-triangle faceted approximation over each UV cell). It also derives minimum and maximum from those actual cell fluxes and the grid average as total recorded power divided by the summed numerical cell areas. The averaging domain is the profile's UV bounding rectangle, not necessarily the clipped optical profile or exact analytic surface area. Peak coordinates identify the center of the maximum-flux cell; equal peaks use first row-major order. The GUI stores the completed grid and statistics together, invalidates the result on failed rebin, and displays those values instead of recalculating a separate constant-cell-area approximation. The interactive GUI and the shared nonvisual scripting backend (used by both GUI and headless CLI scripts) now serialize the same completed `binsFlux` values via `FluxAnalysisTsvWriter`; neither export layer recalculates area or normalization from geometry. The TSV row order, optional coordinate columns, units header and script signatures remain compatible, but curved/nonuniform cell values are corrected and all doubles are written with round-trip precision. For coordinate output the legacy x(m)/y(m) labels denote local surface parameters (UV), which are not necessarily lengths on curved shapes. The canonical benchmark algorithm and frozen reference remain unchanged.

## Shared scene instance-tree construction

`SceneInstanceBuilder` in `source/application/core/` is the single authoritative algorithm for constructing the runtime `InstanceNode` hierarchy. `build(TSceneKit*)` constructs the scene and layout occurrences and recursively visits child groups using `insertSubtree(parent, node, row)`. Separate occurrences of a shared Coin3D `SoNode` receive distinct `InstanceNode` objects, preserving per-occurrence parentage and child order.

The headless `TracePreparation` path owns a builder-produced tree unless a caller explicitly borrows a pinned tree for synchronous scripted photon-export append. The GUI's `SceneTreeModel::setDocument()` also uses `SceneInstanceBuilder::build()`; `insertCoinNode()` and `Paste()` use `insertSubtree()` for nested groups. `SceneTreeModel` remains responsible for Qt indexes, the mapping from Coin nodes to their instances, interactive insert/delete/cut/paste and undo/redo. This unifies **tree construction**, not GUI/headless tree ownership or Qt editing responsibilities.

The merged instance-tree refactor did not itself change ray propagation. The subsequent scene-level BVH replaced the original recursive `InstanceNode` nearest-hit traversal; shape-specific mesh BVHs remain separate.

## Scene-level BVH acceleration (merged)

`SceneBvh` in `source/kernel/run/` indexes traceable `InstanceNode` shape occurrences, retaining their original order and distinct identities while partitioning by world-space bounding-box centroids. It does **not** own scene nodes or alter the authored Coin3D/Qt model. Its read-only index is built in the common `TracePreparation::prepareResolvedTrace()` path after the layout's `updateTree()` and sun-aperture setup; the prepared context owns it for the complete worker execution. Repeated trace preparation, including post-tracker or GUI transform changes, rebuilds the index. A single shape also uses the BVH. Non-finite or nonconservative shape bounds cause explicit trace-preparation failure, not a silent slower path.

`RayTracer` queries the BVH for nearest-hit geometry and continues using the **same** `InstanceNode` occurrences for material interactions, photon identities and callbacks. Equal-distance hits retain authored first-occurrence precedence. The original recursive `InstanceNode::findNearestHit()` is removed; `InstanceNode::intersectShape()` preserves the shape-level intersection mathematics. Nearest-hit tests use a **test-only linear occurrence scan** as an independent spatial-search oracle. The BVH-only cleanup passed **213/213 Windows Release CTests**, including expanded per-ray scientific regressions and native GUI tests. Its 70M-ray heliostat-field simulation matched the original binary exactly in the scientific outputs and complete flux-grid hash, with a measured **93.323% paired time reduction**. Timing stability remains formally inconclusive; [PR #72 cross-platform CI](https://github.com/CST-Modelling-Tools/tonatiuhpp/actions/runs/45521725484) succeeded on Windows, Ubuntu and macOS, and the feature merged as `34f01640ce638976137c87c74acfe6c7cdd03a36`.

## Official scientific plugins

The currently built and installed official plugin targets are declared in `source/plugins/CMakeLists.txt`: `AirMirval`, `MaterialSpecular`, `PhotonsFile`, `ShapeElliptic`, `ShapeFunctionXYZ`, `ShapeFunctionZ`, `ShapeHyperbolic`, `ShapeMapN`, `ShapeMesh`, `SunBuie`, and `SunGaussian`.

Other historical plugin source directories may still exist in the repository but are **not** automatically part of the active build. Do not delete a plugin solely because its CMake subdirectory is disabled: first check scene-file compatibility, factory registration, installation behavior, and test/fixture use. The maintainer has confirmed that no separate legacy third-party binary plugins require compatibility certification.

## Scientific acceptance boundaries

The published [v0.1.8.28 acceptance record](release-acceptance-v0.1.8.28.md) documents Windows Release and three-platform development checks plus a fresh 500-million-ray candidate. That run passed integrity and the predefined power/peak numerical tolerances, but its grid hash was **not identical** to the frozen historical reference because of intentional physics changes. Formal reduced-ray performance assessment was **INCONCLUSIVE / UNSTABLE ENVIRONMENT**, not a benchmark PASS. The frozen historical reference must not be regenerated or changed.

Shared instance-tree construction is merged into `master` through [PR #70](https://github.com/CST-Modelling-Tools/tonatiuhpp/pull/70), with Windows Release **209/209 CTests PASS** and Windows, Linux and macOS [CI #45439316050](https://github.com/CST-Modelling-Tools/tonatiuhpp/actions/runs/45439316050) passing native acceptance. The **merged BVH-only implementation** passed local Windows validation and its own [three-platform CI](https://github.com/CST-Modelling-Tools/tonatiuhpp/actions/runs/45521725484). A fresh 500M-ray candidate simulation at the feature source commit also reproduced the complete published v0.1.8.28 candidate flux-grid hash; see the [published v0.1.8.29 acceptance record](release-acceptance-v0.1.8.29.md). The tagged release source is `732e7dc767fe52c885d74573cc586221b58fb15c`. See [Scientific validation](scientific-validation.md), [Testing](testing.md) and the [release checklist](release-cycle-checklist.md).


## Camera projection and environment rendering (v0.1.8.31 candidate)

The authored World/Camera fields control the live viewer: position in world metres, rotation as azimuth/elevation in degrees (north = 0, looking along +Y), and perspective angle in degrees (default 30). Disabling perspective selects a real orthographic camera with explicit `orthographicHeight` in metres (default 1000); the angle is retained for perspective and the directional sky. Invalid angles and heights fall back to their defaults when applied to a live view. A resize changes framing aspect, not the authored lens or scale. Camera edits synchronize the presentation before explicit rendering; navigation updates the camera fields without feeding back into the authored edit path. The background has its own origin-centred angular camera and clipping interval, follows viewing orientation, and is excluded from scene bounds and picking. It has no role in the optical ray tracer.

The Windows desktop executable is linked for the GUI subsystem. The dedicated CLI retains its console subsystem and is the supported interface for terminal automation.

## Shared installation update response

The GUI and CLI share `IfwUpdateService`, which launches the discovered MaintenanceTool with `check-updates`. A successful process response is classified structurally with QtCore's XML reader: the `updates` root contains zero or more `update` records with nonempty component IDs and versions. Timestamped IFW log lines around XML are excluded from parsing but retained in displayed details. Explicit legacy status lines remain supported, including IFW 4.7's no-update message. Invalid, contradictory or unknown responses fail without fabricating an available/absent update; failed processes retain failure status even if output looks valid. Installer execution, discovery and the scientific kernel are unchanged.

## Dependency minimization and reuse

Use the C++ standard library, Qt and Eigen where suitable; inspect the
existing project before adding functionality. Retain one implementation of
CSP-specific physics. New dependencies need demonstrated benefit and
portable maintenance; review redundant mathematical utilities separately
from behavior-preserving migrations. See [AGENTS.md](../AGENTS.md).


### Native file-based scientific CLI (M4.4.8 candidate)

A separate CMake configuration, `TONATIUHPP_NATIVE_CLI_ONLY=ON`, builds the
ordinary CLI target against the same numerical library without Coin or SoQt
discovery. Its file-based session owns the prepared scientific document,
dispatches the same parallel executor, resolves canonical paths to distinct
scientific occurrences and writes the shared CLI and benchmark result formats.
It does not load or traverse a renderer scene. Qt Qml still hosts scripts;
native supported file-first operations do not require an editable Coin scene.
The full compatibility build retains legacy authoring, photon export and
plugin support. Native result metadata distinguishes the backend; this
boundary is transitional, not a claim that the full GUI or all scripts
are yet Coin independent. See [scientific migration](scientific-coin-independence.md).

### M4.5 — native authored editing and shared File photon export (locally accepted)

The native-only CLI retains one authored ASCII project with lossless bytes and
its derived ScientificDocument revision. Each supported edit is interpreted
and validated before publication; failure leaves the prior revision and
authored bytes intact. An active trace pins a scientific snapshot, independent
of future project saves. Native scripts can use `tn.loadScene(path)`,
`tn.listSceneNodes()`, `tn.SetValue(groupURL, "translation", "x y z")`
(or rotation in persisted degrees, or scale), `tn.replaceNodeBody(url, "{ ... }")`
and `tn.saveScene(path)`. Omitting `scene` from native trace/analysis options
uses the loaded document, rather than a temporary Coin file. Edits reject
ambiguous occurrence paths and implicit changes to shared definitions; only
the supported scientific grammar is accepted.

Native `trace-scene --photon-export-dir ABSOLUTE_EMPTY_DIRECTORY` and
synchronous `tn.traceScene({noExport:false, photonExportDir:directory, ...})`
reuse the File plugin's serialization implementation, with session-scoped
occurrence identifiers and canonical surface paths. The original binary
record format and metadata remain unchanged. Optional File basename, segment
size and occurrence filters are supported; completion is required before
metadata is written. Asynchronous script traces still require no export.

This is not final M4.5 dependency closure. The full GUI still uses its
Coin-owned editing and presentation adapters. Native authoring covers the
supported grammar rather than all NodeObject operations and plugin forms.
Direct Filament rendering of the authoritative native editable document and
remaining GUI/plugin migration must precede retirement of Coin and SoQt.
Windows scientific validation passed for this scope; benchmark results and remaining release gates are recorded in PROJECT_STATUS.md.
