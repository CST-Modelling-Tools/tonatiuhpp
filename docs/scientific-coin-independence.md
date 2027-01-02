# M4 — Scientific architecture independence from Coin3D

**Final acceptance:** M4.1–M4.6 are closed. The ordinary GUI/CLI, native document, scientific preparation/execution and Filament presentation no longer build or load Coin3D or SoQt. See [the v0.2.0.0 acceptance record](release-acceptance-v0.2.0.0.md) for the fresh 500M numerical/spatial review, repeatability, Windows validation, three-platform rehearsal and explicitly accepted inconclusive performance verdict. The following sections preserve the migration history, not active dependency requirements. The build process is described in [developer setup](developer-setup.md).


## Decision and audited baseline

Source archive `tonatiuhpp-v0.1.8.33-m4-baseline-46f989b4.zip`, embedded Git archive commit `46f989b4442fe7d893ab45dd0228c830aca17b80`. Archive CRC verification passed. This is the locally accepted M3 baseline, not a published release. Review scope: active scientific kernel, numerical library, simulation, headless and scripting services, official plugins and the native/Filament presentation boundary. This is a source review, not a runtime dependency measurement or validation of a new implementation.

**Decision:** retain the existing analytical optical algorithms and create a Coin-independent scientific model and execution boundary. Neither Coin rendering nor Filament display triangles are a scientific geometry representation. M3's snapshot is explicitly presentation-only, uses tessellated geometry and display appearance, and does not own optical models. Do not promote it to the scientific scene.

M4 has two distinct acceptance levels: (1) the scientific model and computation build and execute without Coin, and (2) the complete CLI supports its ordinary project, script and plugin workflows without Coin after legacy import and authoring are migrated. Coin may remain in an isolated compatibility GUI/import adapter until those consumers are replaced; removing it from the entire installation is a separate final packaging/UI decision. Qt Core, Qt Concurrent, QImage/QPainter for the solar aperture, and existing Eigen numerical support are not targets of this migration.

## Dependency inventory

Counts are direct textual `#include <Inventor/...>` (or quoted equivalent) in C++ headers/sources, including historical files in those directories, not compiled dependency counts. Transitive dependencies through Coin-backed base classes and build targets are additional.

| Source area | C++ files | Direct Inventor include |
| --- | ---: | ---: |
| `source/kernel` | 143 | 49 |
| `source/libraries` | 65 | 3 |
| `source/application/core` | 25 | 3 |
| `source/application/headless` | 8 | 0 |
| `source/application/script` | 33 | 5 |
| `source/application` (includes preceding application areas) | 185 | 48 |
| `source/plugins` | 59 | 12 |

Zero direct includes in the headless directory does **not** imply zero Coin dependencies: `HeadlessCommandRunner` calls `TonatiuhCore::initializeCoin()`, creates `CorePluginRegistry`, loads via `SceneLoader` and prepares a shared Coin-backed scene. The active root CMake configuration requires Coin; `TonatiuhppLibraries`, `TonatiuhppKernel`, `TonatiuhSimulation`, `TonatiuhScripting`, `tonatiuhpp-cli` and the eleven active official optical/export plugins link it directly. The existing one-kernel and no-Widgets/SoQt checks are valuable but do not establish Coin independence.

| Boundary | Current dependency | Migration responsibility |
| --- | --- | --- |
| Numerical utilities | `libraries/math`, `sun`, `DistMesh` use local numerical types; the same library also compiles `Coin3D/MFVec2`, `UserMField`, `UserSField`. | Reuse existing math; separate Coin-backed field support into compatibility linkage, retaining a single implementation/export owner. |
| Authored model | `TSceneKit`, `WorldKit`, `TSeparatorKit`, `TShapeKit`, `TArrayKit`, `TTransform`; Coin node-kit parts, fields, reference counts, sensors, name/type system. | Neutral resource definitions and ordered distinct occurrences; a compatibility adapter initially owns legacy Coin data. |
| Optical models | `TNode : SoNode`; `ShapeRT`, `ProfileRT`, `MaterialRT`, `SunShape`, `AirTransmission`, `TrackerArmature` inherit it. Their parameters, plugin factory initialization and field callbacks are Coin-backed. Some shapes generate Coin display meshes. | Extract each existing physical implementation and value parameters once. Legacy fields delegate to the same numerical implementation; rebuild official plugins, not a second plugin physics stack. |
| Transform and tracking | `tgf::makeTransform(TTransform*)` builds/transposes a float `SbMatrix`; `TSceneKit::updateTrackers` and `TrackerKit` resolve parent transforms, targets, armatures and write Coin transforms. Tracker shape sensors also build display OBJ meshes. | Preserve coordinate convention, operation order, existing rounding and authored/solved distinction. Separate solver values from parent writes and display responsibilities; preserve headless tracker opt-in. |
| Preparation and launch | `TracePreparation`, `SunKit`, `SunAperture`. World bounds, Sun pose, disabled URLs, optical boxes and `QPainter` raster determine aperture cells and weight. | Extract neutral prepared aperture data and construction, preserving the existing raster, dilation and cell order. Move field resolution to the adapter. |
| Occurrence traversal and intersection | `SceneInstanceBuilder` traverses Coin kits. `InstanceNode` stores a borrowed `SoNode*`, owns children, computes bounds from shape/profile, resolves optical material and tests exact Coin types in intersection. `SceneBvh::collect` branches on Coin type IDs; unary-chain/nearest-hit tie rules matter. | One prepared occurrence representation with typed immutable scientific resources, ordered children, equivalent world transforms/bounds and identity. Preserve the existing BVH and intersection code, not a second traversal or mesh ray tracer. |
| Propagation and output | `RayTracer` uses prepared geometry, Sun aperture/shape, air and material; `MaterialRT::interact` makes the one categorical roulette decision. `Photon`, ISPA selection, exports and `PhotonsFile` rely on occurrence pointer identity, URL and world-to-object transform, including sun origin records. | Retain ray loop, random streams, observation policies, worker/chunk scheduling and physical normalization. Provide neutral identity and metadata with lifetime spanning trace, export and scripted append. |
| Document I/O, scripting and factories | `SceneLoader` reads `#Inventor V2.1` via `SoInput/SoDB::readAll`, checks TSceneKit version 2020; `ScriptSceneDocument` writes with SoWriteAction; `NodeObject` and ScriptSceneServices expose fields and node structure; `ScientificFactoryCatalog` shares built-ins. | Native authored model, stable typed field registry and file compatibility adapter; preserve existing URLs, DEF/USE sharing, version, custom plugin fields, asset paths, external scripts and error behavior. Do not silently drop unsupported content. |
| GUI and visualization | Coin/SoQt editor, tree, camera, draggers, field notifications and display graph; Filament extracts authored mesh/appearance/occurrences via `experiments/renderer/native` and currently falls back for unsupported nodes. | Both viewers become consumers of canonical scientific state. Filament processes display meshes only. Keep Coin compatibility until editing/rendering parity and legacy support are accepted. |

### Existing scientific strengths and invariants

- `Ray`, `vec3d`, `Transform`, `Matrix4x4`, `Box3D`, random engines, and the mathematical portions of intersections, probabilities and tracker solvers are local implementations. Coin does not perform solar photon propagation. A full rewrite is not justified.
- `SimulationSession`, `TracePreparation::prepareResolvedTrace`, `RayTraceExecutor`, `SceneBvh` and `RayTracer` are already shared between GUI/CLI/scripting. Build new boundaries around these rather than introducing a parallel simulation service.
- Preserve single categorical material sampling, air-vacuum no-draw policy, random draw count/order, power-per-ray calculation, rays/chunks/seeds and photon record order/meaning. Preserve exact same-platform deterministic results including aperture ordered cells, hit coordinates/distances, front/back, oriented power and local/global photon exports. Do not optimize/change precision during migration.
- Keep shared resource identity distinct from occurrence identity (including coincident instances and ambiguous duplicate URLs), world transform precision/conventions, authored order, disabled-node selection and tracker policy. A neutral ID must not rely on a GPU entity, URL uniqueness or pointer reuse across documents.
- Keep lifetime and synchronization semantics: current prepared context borrows GUI or owned headless scene, workers join before resources release, and script append pins the tree. Do not copy entire optical geometry per ray, silently resolve stale IDs, or mutate scene parameters while tracing.

## Implementation sequence

Use a few reviewable architectural milestones, each with a working existing GUI/CLI; no release or branch merge is implied by local acceptance.

1. **M4.1 — Prepared solar aperture and launch boundary.** First extract the existing grid bounds, pixel occupancy, ordered cells, sampling and area into a Coin-free scientific value/service accepting pre-resolved local `Box3D` and transforms in authored order. `SunAperture` retains legacy disabled-node field and graphical bounding behavior; `SunKit` remains adapter for Sun pose and shape/profile resolution. Preserve the grid pixel format, six polygon draw order, point rasterization, no-antialiasing and neighborhood dilation. Move launch data to the existing prepared context with stable lifetime; keep sun occurrence identity for physical photon records. Split numerical support from Coin fields where needed to build this component without Coin. Do not replace QPainter or change precision. The existing `ScientificSunSizing.RepeatedPreparationPreservesOrderedApertureCells`, fixed-seed native signature/history checks and full scientific regression are the primary validation; confirm the isolated aperture implementation builds/links without Coin, while the compatibility adapter and complete program still pass. No general scene schema or new testing framework in this milestone.
2. **M4.2 — Optical resources and tracking.** Move existing material, air, sunshape, profile, shape and tracker operations and parameters to independent reusable scientific types, including active official plugins. Introduce neutral implementations in coherent groups, adapting existing Coin fields/factories and visualization generation to them. Rebuild plugin binaries against the evolving API; don't promise third-party binary ABI compatibility. No duplicate roulette, analytic intersection, Sun distribution or tracker algorithms. Cover all active plugin types, imported geometry/assets, field edits and saved/solved tracking.
3. **M4.3 — Prepared scientific scene and common simulation.** Replace live Coin node/type access with typed resources and stable occurrences in the existing preparation/instance/BVH/ray tracer path. Preserve ownership, nearest-hit ties, ISPA orientation, selection filters, export and script append semantics. A Coin-free build of the scientific targets must execute representative simulations without loading Coin (including transitive dependencies), using exactly the same implementation as the GUI. A temporary legacy adapter may still link Coin to resolve older documents; this is not yet a Coin-free ordinary CLI.
4. **M4.4 — Authoritative authored model, legacy I/O, scripts and plugins.** Transfer scientific authority from Coin to the neutral document model. Keep a single source of truth for edits and tracking, with one-way adapter projections where needed; no long-lived independently editable mirrored model. Migrate normal CLI file loading, scene validation/catalog, scripts, factory registry, saving and asset resolution. Design/verify a portable versioned project representation and lossless support or explicit migration of current .tnhpp files, including DEF/USE and official plugin fields. If legacy reading needs an isolated Coin converter initially, disclose that separately; a Coin-free CLI requires removing that runtime requirement from the ordinary workflow.
5. **M4.5 — Integration and dependency closure.** Verify GUI and CLI use the same scientific core, render both presentation choices until compatibility is explicitly retired, and validate Windows/Linux/macOS native builds/loaded dependency closure. Remove obsolete Coin link and init paths only when their consumers are migrated. Coin-free scientific targets and ordinary CLI are the objective; complete removal of Coin/SoQt from the GUI/installer is conditional on replacement of the remaining editor/rendering/legacy adapters.

## Acceptance and release discipline

Reuse the existing noninstalled suites (`tests/scientific`, `tests/integration`, `tests/architecture`) rather than instrument the production application or add an assessment platform. Compare the exact pre-migration archive/baseline and same-machine candidate using existing fixed-seed trace/history signatures, photon exports, aperture cells, independent BVH oracles, ISPA, flux grids, tracking, document round-trips and script tests. The baseline recorded 234 native Windows CTests, including 187 scientific labels; that is prior evidence, not a new M4 result. For unchanged physics, require retained deterministic outputs, investigate first divergence rather than relax tolerances or rewrite references. Compare controlled performance against the last published release separately from correctness; do not infer performance from theoretical decoupling.

Final acceptance includes a configured scientific build/link/run without Coin discovery or load, native cross-platform GUI/CLI and installer compatibility, same-revision CI, exact fresh canonical 500M gate with immutable historical reference and controlled previous-release comparison per [release checklist](release-cycle-checklist.md). Local M3 sign-off does not waive these gates. Work may proceed locally on M4 as requested; no push, merge, tag or publication is authorized.

## M4.1 local acceptance

The dependency inventory above records the audited M3 baseline. M4.1 now
places `PreparedSunAperture` in the existing numerical library; the old Coin
node delegates to it after resolving analytical local bounds and transforms.
The prepared context owns the aperture, Sun transform and irradiance. The
legacy sun occurrence remains the identity used by photon records. The
physical propagation, SunShape and AirTransmission interfaces are unchanged.

The same numerical target builds independently with
`-DTONATIUHPP_NUMERICAL_ONLY=ON`, Qt Core/Gui and Eigen. The three legacy
Coin field implementation units are owned by the kernel target instead.
The optional isolated test runs against the real numerical library, not a
second scientific implementation; the normal regression suite remains the
primary acceptance gate. Build all native components and official plugins
from the same revision because internal C++ symbol ownership changed.

The maintainer confirmed the independent Windows numerical build/test,
DLL imports without Coin/SoQt, complete Release build, exact pre/post
hit signatures and ordered ray histories, and 234/234 native CTests.
Cross-platform and release acceptance remain open.

## M4.2.1 local acceptance

Atmospheric transmission (Vacuum, Exponential, Polynomial, MIRVAL) and
solar distributions (Pillbox, Gaussian, Buie) are now neutral models in
the existing numerical target. Coin adapters resolve parameters and
retain field/sensor behavior, including cached solar distribution state.
The prepared context owns immutable models. Null atmosphere keeps its
historical no-roulette behavior; the established Random stream and
physical propagation are unchanged. No general-purpose mathematical
functionality or external dependency has been added.

The maintainer confirmed the independent numerical test, native regression
suite and all eight fixed-seed before/after comparisons passed, including
finite solar spread and non-vacuum air. Cross-platform acceptance remains
open. M4.2 continues with optical materials, geometry and tracking.

## M4.2.2 local acceptance closed

All active optical materials now use the same numerical implementation of
interaction probabilities, the existing shared Russian roulette and outgoing
ray generation without Coin. Legacy material nodes construct the neutral
models from authored parameters. The BVH owns one immutable model per
unique material pointer and holds a borrowed model pointer on each active
leaf, without merging scientific occurrence IDs. Transparent leaves retain
their original bounds/order but are ignored by intersection. The shared
Fresnel/specular slope code and the identical pass-through models have been
consolidated, not replaced by different formulas. Differential surface
frames are borrowed from the established analytical intersection result.

Acceptance uses the existing independent numerical executable, exact
pre/post material traces, and full native regression including optical
roulette, transparent/virtual semantics, nearest-hit ties, plugin
behavior and prepared material lifetime. Internal material plugin C++ ABI
changes require a coherent rebuild. Windows local validation passed all
234 native CTests and all 12 exact fixed-seed material comparisons.
Cross-platform validation, geometry and tracking remain open.

## M4.2.3 local acceptance closed

All built-in and official plugin intersection algorithms and the six profile
containment/bounds algorithms are numerical resources. The prepared BVH
captures one immutable shape/profile per unique authored resource; meshes
share their existing scientific triangle data and acceleration structure
rather than copying or resorting it per trace. FunctionXYZ, FunctionZ and
Mesh use the one formerly duplicated triangle/BVH implementation. No
display mesh generated by Filament participates in scientific propagation.
The differential geometry record contains only numerical hit data; authored
occurrence identity remains in the intersection record. Legacy shape
adapters delegate to the same numerical methods for native preparation
and visual sampling. Authored mesh construction (including Qt JavaScript
functions), file loading, Coin sensors and scene transforms remain in
their existing adapters pending later document/scene migration. The
shape/profile native plugin C++ interface requires a coherent rebuild.

Windows local acceptance passed: the independent numerical CTest, DLL
dependency inspection (no Coin or SoQt), all 234 native CTests (187
scientific), and all 24 exact fixed-seed comparisons across 12 shape
configurations. The existing headless trace harness processes pending
Coin sensors after loading to initialize function-generated geometry in
both baseline and candidate. This is still an authored-adapter dependency.
Cross-platform verification remains pending. No new production test
instrumentation or dependencies.

## M4.2.4 and M4.2 local native acceptance closed

The one- and two-axis solvers, joint/facet value geometry, coordinate
conversion, local/global aiming and solution selection now reside in
`TonatiuhppLibraries`. Each authored armature owns its numerical solver value
and refreshes it at the existing sensor boundary; the two-axis drive
variant inherits its scientific update. No Coin types enter the solvers.
The existing vector/transform/periodic interval utilities and Qt containers
are reused; no general-purpose math or external dependencies are added.
All ten original numerical method bodies are preserved after member
substitution, including candidate order, travel limits, five iterations
and the 1 mm residual threshold. The legacy default-angle field values
are passed through unchanged, not silently reinterpreted. The authored
target angles and child transforms retain their existing conversion and
rounding. The display drive linkage, meshes, enabled/update policy, tracker
hierarchy traversal and authored field notification still use Coin.

The internal armature/solver C++ ABI requires rebuilding the kernel,
application and native plugins. Existing project fields and file syntax
are unchanged. Acceptance uses the existing numerical test plus fixed-seed
before/after hit and ordered-history comparisons for one-axis, two-axis
global and local aiming, and the inherited drive solver, then the native
regression suite. Windows native acceptance passed all 234 CTests
(187 scientific) and all eight exact comparisons across four tracker
configurations, each with 100000 primary rays. The isolated numerical
CTest and DLL dependency inspection for this revision have not been
separately reported. Cross-platform verification remains pending.
M4.3 will move prepared occurrences and propagation; M4.4 will migrate
authored tracker state, scene updates and document ownership.


## M4.3 local native acceptance closed — prepared scene and propagation

`PreparedScene` owns the existing numerical BVH and its ordered occurrences.
Each surface has a scene-local ID, conservative world-space bounds, exact
copies of the direct and inverse transform matrices, and shared immutable
scientific material, shape and profile resources. Zero denotes no occurrence,
one the sun; surface IDs are unique. IDs are not persistent project identifiers.
The BVH retains original occurrence-order tie breaking, existing caller-hit
priority, root culling and conservative bound checks. Transparent leaves retain
their ordering and bounds but do not physically intersect. Primitive
intersection arithmetic is shared with the legacy single-surface query.

`ScientificRayTracer` is the single existing launch/propagation implementation,
now using only numerical resources and occurrence IDs. Its optional outputs
carry hits, ordered histories, photon paths and oriented interaction events.
It retains the existing random stream, air transmission policy, material
decisions, terminal energy counts, path IDs, selection filters and callback
ordering. `StandardRandom` and `RayEnergyBudget` are moved to the same numerical
library; the previous kernel headers are compatibility includes.

`SceneBvh` collects authored occurrences and maps IDs to existing instances.
The native `RayTracer` translates numerical output back for existing consumers.
A prepared scene can be used without the authored tree, but the legacy adapter
requires its authored mapping to remain valid. No Filament geometry is used.
The normal CLI, scene parser, tracker orchestration, scene preparation and
plugins still use Coin; M4.4 and final dependency closure remain necessary.
The chunk conversion for photon recording and per-leaf transform snapshots add
storage; the measured performance difference below is accepted for this
intermediate milestone, not proof of equivalent performance.

The existing independent numerical CTest now exercises a genuinely prepared
scene with reflection, absorption, nearest-hit ties, immutable placement,
photon capture, oriented events and atmospheric termination. Focused GCC
smoke with minimal Qt type substitutes passed, not a native Qt build.
Windows Release local acceptance passed after isolating the shared history
termination enum and disambiguating the benchmark-only grid type. The
independent numerical CTest and direct DLL import inspection (no Coin or
SoQt), 13 fixed-seed before/after scientific hit, ordered history and photon
export comparisons, exact binary field flux-grid comparison and all 234
native CTests (187 scientific) passed.

The matched 10-million-ray field benchmark produced identical receiver power
(42.22007492893063 MW) and identical binary flux grids. Runtime was 1.322 s
before and 1.391 s after; throughput was 7564296.52 and 7189072.61 rays/s,
respectively (+5.22% elapsed time, -4.96% throughput). The observed difference
is accepted for M4.3; a single short benchmark pair does not establish a
systematic performance change. The full 500-million-ray release benchmark
and cross-platform verification remain pending. M4.4 is next; no push or
merge authorized.


## M4.4.1 local scientific acceptance closed — neutral occurrence layout

The first authored-model boundary moves scientific placement, conservative
bounds, solar-aperture selection (including disabled paths and whole
subtrees) and ordered leaf collection out of Coin-aware recursion. The
existing geometry, transforms, BVH and tracer are reused. Shared geometry
resources remain shared and each occurrence retains distinct placement and
original ordering. The adapter retains exact Coin transform conversion and
legacy identities for current file, GUI, script and photon-output compatibility.

The layout is temporary preparation data, not the authoritative persistent
document. Coin remains authoritative for editing, tracker mutation, legacy I/O,
factory registration and normal CLI loading. These must still be migrated
before M4.4 can close; the ordinary CLI is not yet Coin-free. No new external
dependency, file format, second tracer or production test instrumentation is
introduced. Preparation allocates extra temporary per-occurrence storage;
large-field performance remains an explicit acceptance concern.

Acceptance: the independent numerical CTest (nested transforms, shared
resources, duplicate paths, disabled subtrees, hit order, invalid hierarchy
and bounds), numerical DLL direct-import inspection, exact before/after
hit signatures, ordered ray histories and photon exports including an
authored DEF/USE scene, exact field flux-grid comparison, matched field
benchmark timings and complete native regression suite. Windows local scientific acceptance passed: independent numerical CTest,
numerical DLL direct-import inspection, all 16 exact scientific comparisons,
exact field flux grid and 234 native CTests (187 scientific). For 10 million
rays, the same receiver power (42.22007492893063 MW) was obtained in 1.269 s
before and 1.459 s after (+14.97% time, -13.02% throughput). Timing includes
scientific preparation. One short pair cannot isolate the cause or establish
a sustained performance regression. Local scientific closure does not close
the final performance gate: the consolidated 500-million-ray reference
benchmark and cross-platform verification remain pending. M4.4.2 is next.
No push or merge.


## M4.4.2 local scientific acceptance closed — independently owned scientific document input

The Coin-independent numerical library now exposes an in-memory document
owner for scientific hierarchy, surface resources, placement, solar
distribution, irradiance, atmospheric transmission and aperture exclusions.
A native client can replace a validated topology, edit a surface or its
placement, change the world, then resolve and prepare the existing
`PreparedScene` and `PreparedIllumination` and run the existing
`ScientificRayTracer`. This is not a second solver or numerical library.
The shared scientific resource handles are immutable by contract. Explicit
placement edits and prepared BVH transforms detach both existing matrices
verbatim rather than reinverting them.

Ordinary GUI and CLI simulation adapters populate the same owner from the
current legacy document. They retain current occurrence identities for
photon exports and selection. Solar aperture sizing is centralized using
the historical bounds, angular margin and 10 m launch clearance. The legacy
adapter retains the existing Coin float-rounded source frame (to preserve
deterministic historical outputs); a newly constructed native document has
a numerical source frame. Its prepared world supplies the same worker
inputs and the legacy display aperture receives a projection. The original
vacuum convention (null atmospheric resource, no random draw) remains.

This is the native scientific model and preparation boundary, not the
completed authoritative editable GUI document or a new file format.
Ordinary legacy file loading and saving, scene tree editing/undo, script
mutations, tracker application and plugin factories still use Coin.
M4.4 must continue with these ownership and persistence transitions before
M4.5 dependency closure. The independent test and exact before/after
comparisons (including all three existing solar distributions) validate
this boundary. Windows local scientific acceptance passed: independent
numerical CTest, numerical DLL direct-import inspection, all 20 exact
scientific comparisons, exact field flux grid and 234 native CTests (187
scientific). The 10-million-ray benchmark produced identical receiver power
(42.22007492893063 MW) in 1.334 s before and 1.452 s after (+8.85% elapsed time,
-8.13% throughput). The benchmark includes scene preparation; the repeated
indications of reduced throughput require controlled comparisons, not
compounding the effects from short benchmark pairs. The final performance
gate, including the 500-million-ray reference benchmark and cross-platform
verification, remains open. M4.4.3 will address independent project persistence
and legacy file compatibility. No push or merge.


## M4.4.3 — independent authored persistence boundary (local scientific acceptance closed)

Project persistence is separate from the prepared numerical scene. A
prepared BVH is not a suitable editable file: it lacks authored tracker
configuration, resource sharing, plugin fields, comments, and presentation
state. Retain the established Inventor ASCII format instead of introducing
an incompatible reduced scientific snapshot or a second persistent format.

- `ProjectDocument` lives in TonatiuhppLibraries and uses Qt byte/file
  primitives. It indexes nested brace and bracket blocks without Coin,
  respecting quoted/escaped strings and comments. Reads and structural edits
  are transactional; unedited bytes are preserved exactly, including DEF/USE,
  unknown node types, arbitrary field spellings and paths. It is not a
  semantic validator or plugin factory.
- Atomic writes use Qt's QSaveFile or a same-directory no-overwrite temporary
  publication; a failed write cannot truncate a previously saved project.
  GUI and script saves now share the compatibility serializer and native
  writer; retain the six-digit legacy serialization precision, and preserve
  script save verification and refusal to overwrite.
- Normal project loads still use the Coin semantic reader and existing
  project-relative asset search. Binary Inventor imports remain on that
  unchanged compatibility path. The independent ASCII API does not claim
  binary support. External assets are referenced, not embedded; the project
  format and path semantics remain unchanged.
- The independent test exercises structural edits, transactional failure,
  byte-exact round trips of repository ASCII projects, and publication.
  External validation repeats the scientific comparisons, including actual
  script save/reload of shared and tracked scenes, exact field flux grid and
  the complete regression suite.

The authoring tree is still Coin-owned in the GUI. A typed authored-resource
factory and mapping directly from persisted fields to ScientificDocument
(including trackers, scripts and plugin lifecycle) remain necessary before
ordinary CLI/GUI project operation can be described as Coin-independent.
No new physics or production assessment hooks.

On 2026-12-30 the maintainer reported successful Windows Release validation
(evidence directory `TonatiuhPP-M443-20261230-180559382`): all 26 exact
scientific comparisons, including actual shared-node and tracker save/reload,
exact binary field flux-grid equality, and 234 of 234 native CTests (187
scientific). The independent numerical build, project round-trip CTest and
direct DLL import inspection are gates of the completed validation script.

The matched 10-million-ray benchmark retained receiver power
(42.22007492893063 MW), with 1.370 s and 7299270.07 rays/s before and
1.337 s and 7479431.56 rays/s after (-2.41% elapsed time, +2.47% throughput).
This single short pair shows no observed degradation, but does not establish
a sustained performance improvement or resolve the earlier variations.
Consolidated paired performance assessment against the published stable
release, the 500-million-ray reference gate and cross-platform verification
remain pending. M4.4.4 will address the independent interpretation of
persisted scientific project data and construction of ScientificDocument
while retaining legacy compatibility. No push or merge authorized.

## M4.4.4 — independent scientific interpretation (local scientific acceptance closed)

`ScientificProjectReader` uses the structural project document and an explicit
authored-field schema to construct the existing numerical `ScientificDocument`.
It maps supported analytical shapes, profiles, materials, sun and air models
to their shared physical implementations, with the original authored defaults,
units and float field storage where applicable. Standard transforms use the
existing double-precision numerical implementation rather than reimplementing
Coin's quaternion and matrix rounding. Qt remains the only file/text dependency;
there is no new mathematical or rendering dependency and no second tracer.

The interpreter preserves distinct shared-resource occurrences and rejects
unresolved/ambiguous references, unsupported scientific fields and unsupported
scientific node types. A native caller may explicitly choose
`TrackerPolicy::UseStoredPlacements` for layouts with saved tracker orientations.
This represents the as-saved system, not a tracker-update operation. The default
rejects trackers; procedural/asset-backed shapes, generated aliases, other
extensions, air polynomial presets and binary project imports remain on the
existing compatibility path. Presentation-only information is not used as
scientific geometry. The GUI, ordinary CLI, and legacy plugin loading are
unchanged. This is an initial independently usable scientific reader, not
complete replacement of the Coin authoring model.

Independent validation constructs and traces a shared-resource project and real
fixtures including the 3,944-surface benchmark field as saved, checks malformed
and unsupported input rejection, and compares native and legacy input bounds,
placements, sun direction, aperture and aggregate energy accounting. The direct
comparison's limits are 10 micrometres for small-scene placements, 1 mm for
field placements, 2% relative aperture area, 2 percentage points of launched
rays for surface absorption/escape, and 4% of incident power for total absorbed
power. These are preliminary acceptance bounds, not a receiver flux accuracy
certification. No tolerance is introduced into the existing 26 exact scientific
comparisons or exact binary flux-grid comparison. Direct receiver-specific
native-path equivalence and performance, complete tracking/plugin/asset
interpretation, GUI adoption, and cross-platform verification remain open.
On 2026-12-30 the maintainer reported successful Windows Release validation
(evidence directory `TonatiuhPP-M444-20261230-195415768`): independent
numerical build and direct native-reader comparisons passed, all 26 exact
scientific compatibility-path comparisons passed (including shared and tracker
save/reload), the binary field flux grid matched exactly, and all 235 native
CTests passed (188 scientific).

The matched legacy-path 10-million-ray benchmark retained identical receiver
power (42.22007492893063 MW). Before: 1.322 s, 7564296.52 rays/s. After:
1.375 s, 7272727.27 rays/s (+4.01% elapsed time, -3.85% throughput).
This short pair is not sufficient to establish a sustained regression or
quantify native-reader performance. Consolidated paired assessment against
the published stable release and the independent 500-million-ray release
gate remain pending. Direct receiver-specific native-path equivalence and
cross-platform verification also remain open.

M4.4.5 will address independent tracker interpretation and orchestration,
reusing the existing tracking solvers migrated in M4.2.4.
No push or merge authorized.

## M4.4.5 — independent tracker interpretation and orchestration (local scientific acceptance closed)

Active scientific interpretation is opt-in via
`ScientificProjectReader::TrackerPolicy::UpdateTrackers`. The reader captures
typed one-axis, two-axis and driven two-axis armatures, local/global targets,
float-authored shifts, axes, angular limits, facet inputs, default angles
(in the legacy solver's units), target-angle storage precision and tracking
flags. The scientific joint bindings select the same first separator child
and first secondary separator as the Coin adapter. Original authored scale
is retained, and the same `TrackerSolver1A`, `TrackerSolver2A` and
`ArmatureJoint` functionality is reused. Drive endpoint fields are validated
but their hidden presentation meshes do not participate in scientific
tracing.

Native `ScientificDocument::updateTrackers` runs in authored child order,
using the current solar frame and parent transform. A successful update
commits all new local placements and resolved bounds together; an error
does not leave a partially updated document. The reader aims once at the
saved sun with the active policy; subsequent world changes require an
explicit update prior to preparation. Use the same parent frame for the
update and preparation. The stored-placement policy retains previous
behavior and refuses explicit tracking because it has not interpreted the
tracker configuration. The default still rejects tracker-containing files.
No new physics or general-purpose mathematical algorithms are introduced.
Shared mutable group, transform, target and tracker references, multiple
enabled trackers under one parent, unsupported armatures and incomplete
joint layouts require legacy interpretation; shared immutable geometry and
optics remain supported. The ordinary GUI/CLI retain the compatibility
adapter, and native tracking is not yet a full editable authoring system.

Independent numerical acceptance tests exercise the analytical one-axis
normal, repeated sun changes, scale preservation, tracking-disabled flags,
invalid input, and the actual 1,971-tracker/3,944-surface field. Direct
native-versus-Coin tests cover one-axis local/global, two-axis with/without
drives, and the benchmark field with changed solar angles using temporary
copies, not modifications to the reference field. The initial limits are
100 micrometres for small actively tracked scenes and 1 mm for the field,
2% relative aperture area, 2 percentage points of launched rays for
terminal and receiver absorption counts, 4% of incident power for total
surface absorption, and 3% relative receiver power. The field direct
comparison launches 100,000 matched-seed rays; small scenes use 20,000.
These tolerances apply only to independent native/legacy comparisons,
not existing exact fixed-seed signatures or the historical field flux grid.
The legacy-path 10-million-ray before/after benchmark retained exact
power and flux-grid equality. All 26 scientific comparisons and all 236
native CTests passed (189 scientific). A local pass does not certify native
receiver flux-grid equivalence or native-path performance; the consolidated
stable-release benchmark, 500-million-ray release gate, cross-platform
verification and final application/editor/plugin migration remain open.
No push or merge authorized.

Windows local acceptance on 2026-12-30 also passed the independent numerical
build and direct native/legacy tracker and receiver-power comparisons.
Evidence: `TonatiuhPP-M445-20261230-204503416`.

The matched 10-million-ray compatibility-path benchmark retained identical
receiver power (42.22007492893063 MW). Before: 1.310 s, 7633587.79 rays/s.
After: 1.409 s, 7097232.08 rays/s (+7.56% elapsed time, -7.03% throughput).
This short pair is not sufficient to establish a sustained regression or
quantify native tracking performance; recurring slowdowns warrant controlled
assessment against the previous published stable release before final M4
performance acceptance. The independent 500-million-ray release gate,
native receiver flux-grid equivalence and cross-platform verification
remain pending.

M4.4.6 integrates one shared resolved scientific placement revision
and reuses unchanged tracker solutions for ray tracing and presentation. Compatibility and equivalence tests that exercise Coin
remain purposeful while the corresponding production paths exist.
No push or merge authorized.


## M4.4.6 — shared production placement revision (local acceptance closed)

The live editor occurrence tree now owns a lazily resolved scientific
document revision. Coin remains the editable compatibility input; the
neutral layout is derived state, not a second independently editable
model. GUI light preview and TracePreparation size the aperture from this
same revision. Embedded Filament extracts display meshes and appearances
from the actual model occurrences, consuming the world placement already
projected by the scientific document; it no longer rebuilds a private
occurrence tree or independently resolves the same analytical bounds.
Selection maps to the exact occurrence, not a shared authored pointer or
URL. The standalone snapshot tool and headless simulation retain their
run-scoped preparation.

The cache uses the authored layout's notification ID (rather than camera
or aperture state), with explicit invalidation before structural tree
changes and editor renames. Before rebuilding, compare the editor tree
with the actual authored children without dereferencing stale child
pointers; mismatch rejects the operation. Only the GUI/model thread
owns and mutates the live revision. Scientific workers own immutable
prepared geometry, aperture and BVH, while renderer asynchronous tasks
own value-only data. Optical resources and illumination are prepared
for each actual trace; rasterized display geometry is not used for
physical intersection. Derived revisions are discarded on edits.

The automatic Sun notification handler avoids rerunning the established
tracking solver if the layout ID and sun angles have not changed. The
cache is invalidated when tracking is disabled or parents are rebound;
explicit updateTrackers() still forces the original ordered solve. A
target projection done synchronously cancels its redundant delayed
sensor callback. The shared SunKit sizing method checks for a synchronous
tracking-triggered layout change, retries using the final revision,
and rejects unstable preparation rather than tracing stale geometry.

This is a bounded production integration, not replacement of Coin
authoring, ordinary CLI import, script/factory registration or legacy
photon identity. The independent persisted ScientificProjectReader and
native tracking path remain independently validated; do not silently
choose them for unsupported legacy projects or claim exact native receiver
grid parity from the compatibility comparison. Final dependency closure
requires those remaining consumers to migrate. No general mathematics,
additional library, renderer bridge ABI change or production test hook is
introduced.

Windows local acceptance passed: all 237 native CTests (190 scientific),
including the new live-layout regression, tracker and renderer extraction
checks; 26 exact signature/history/export comparisons and exact binary
10-million-ray field flux-grid equivalence. The maintainer confirmed GUI
visual acceptance of tracking, structural editing, ray presentation,
Filament/Coin3D switching and the actual large field. The matched
compatibility-path run preserved receiver power and showed +0.30% elapsed
time and -0.30% throughput; see PROJECT_STATUS.md for the evidence and
limitations. This is not a measurement of viewport reuse or cumulative
performance against the published stable release. Remaining authored-model
and plugin migration, direct native receiver flux-grid equivalence,
consolidated performance, cross-platform verification and final release
gates remain pending.
No push or merge authorized.

## M4.4.7 — Coin-independent parallel scientific execution (local acceptance closed)

The existing worker scheduling implementation is now owned by the
numerical library: stable 10,000-ray chunks, per-chunk MT19937-64 seed
derivation, worker-local surface-power counters, completed-ray terminal
accounting, cancellation, progress and lifetime management. The legacy
RayTraceExecutor is an adapter that binds prepared occurrence identities,
photon buffers and output callbacks; it no longer implements scheduling.
A separate overload of the same scheduler takes ownership of an immutable
prepared ScientificDocument and invokes the same ScientificRayTracer
directly. The native overload supports non-recording simulations; it
does not yet replace legacy photon and oriented-receiver export workflows.
This is not a second ray tracer or an alternate worker scheduler.
No change to the Qt/Eigen dependency policy or file formats.

Windows local automated acceptance passed: the independent numerical
build/test and DLL import inspection, including the real stored-placement
field, serial chunk streams, one/four pool threads, partial final chunk,
zero-ray/overlap rejection and terminal counts. All 237 native CTests
(190 scientific), including lifecycle and oriented-power checks, and all
26 exact compatibility-path comparisons passed with exact binary field
flux-grid equality. The matched 10-million-ray benchmark preserved receiver
power with +4.45% elapsed time and -4.26% throughput. See PROJECT_STATUS.md
for evidence and timing limitations; controlled stable-release comparison
remains required.
A successful worker wait alone does not accept cancelled or incomplete
runs. M4.4.8 targets ordinary CLI loading and scientific result handling.
Native receiver/export parity, authoring/plugin migration, consolidated
performance and cross-platform/release gates remain open.
No push or merge authorized.


## M4.4.8 — Native file-based CLI (candidate)

Configure `source` with `-DTONATIUHPP_NATIVE_CLI_ONLY=ON`, in a separate
build directory. The regular `tonatiuhpp-cli` target links only
TonatiuhppLibraries and the existing Qt Core, Gui and Qml dependencies;
the CMake branch exits before discovery of Coin and SoQt. No Filament
or display is needed. The numerical-only option remains available.

The native build accepts the supported ASCII project subset, `validate-scene`,
`list-surfaces`, `trace-scene --no-export` (including `--update-trackers`),
`surface-power JOB.json`, `benchmark CONFIG.json`, and `run-script` for
file-first scientific work. Script operations include `tn.validateScene`,
`tn.traceScene`, `tn.startTrace` / `tn.cancelTrace` / `tn.finishTrace`,
`tn.runBenchmark`, `tn.runSurfacePowerAnalysis` with explicit `scene`,
`tn.writeJson`, print and DataObject. File paths in native script operations
are resolved relative to the script. File-first traces preserve stored
tracker placements unless explicitly asked to update them.

The common executor's optional oriented-power selection now accepts prepared
occurrence IDs, in addition to the compatibility adapter's pointer-to-ID
mapping. Both use identical integer tallies and normalization. Native
preparation reads a single document and uses trace-leaf order for occurrence
identity (Sun = 1, surfaces start at 2). A missing or ambiguous target is an
error, not a silently empty result. Native outputs include
`scientific_backend: native`; legacy outputs retain their existing contract.
The benchmark's existing receiver binning and binary grid format are shared.

The standalone build is intentionally not yet a full replacement for the
compatibility CLI. Imported Coin plugins, editable NodeObject scripts,
live scene generation and File photon export are not supported in this build.
Unsupported projects fail explicitly. Existing full builds retain these
features; their exact baseline scientific comparisons must continue to pass.
The native interpreter uses double precision placements, so exact equality
of the native and compatibility field grids is not assumed. Compare native
repeats exactly, compare native/compatibility absolute and relative scientific
metrics, and retain the evidence for acceptance. Windows validation and
cross-platform dependency/release acceptance are pending.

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

### Native GUI integration candidate (M4.5, validation pending)

The opt-in native build adds the existing `tonatiuhpp-gui` target with
`TONATIUHPP_NATIVE_GUI=ON` in the independent CLI configuration. It does
not initialize or link Coin/SoQt. Its project editor is the same transactional
native editor used by the CLI. Mesh vertices and normals evaluate the existing
scientific surface and profile implementations, with display-only tessellation
and existing polygon triangulation; optical ray intersections remain analytical.
The display revision uses the same authored hierarchy and numerical transform
resolution, with no second editable graphics scene. The shared Filament snapshot
contract distinguishes this geometry source from legacy Coin display triangles.
A matching rebuilt bridge is required.

Open, new, save, save-as, occurrence tree selection, validated body replacement,
group translation, one-step undo, basic navigation and saved-placement tracing
are the candidate's initial supported workflow. Selected surfaces report both
oriented sides using NativeScientificSession. The saved project camera is read,
but interactive camera changes are not persisted yet. Sky/haze are presentation
only. Native GUI does not yet replace all legacy GUI authoring, active trackers,
arbitrary plugin/asset loading, scripts, exports/flux/ray overlays or package
integration. Unsupported presentation types reject the project or edit instead
of dropping optical surfaces. Rendering and optical accuracy must be validated
separately. Final dependency retirement and cross-platform acceptance remain
open; the production compatibility build is unchanged.

### Native-only build cutover candidate

The ordinary CMake target graph is now native-only: Qt/Eigen numerical library, shared native application services, native CLI and Qt/Filament presentation. The separately built C ABI Filament module is staged beside the GUI. No Coin3D/SoQt packages or legacy kernel targets are discovered from this graph. Historical source and tests remain in the repository as migration references, not active build targets. This does **not** establish full functional replacement: file-backed assets, active tracker visualization, complete desktop authoring, scripting, analysis and ray overlays, all historical regression contracts, and portable installation still require acceptance. Do not release or delete the remaining implementations before their replacement is verified. Windows target import inspection and the historical native field hash are the first validation gates; Linux and macOS must independently build and run the native suite.


### Native GUI functionality migration (candidate)

The current ordinary build uses Qt, Eigen and Filament without Coin3D or SoQt.
The native GUI now edits individual authored components transactionally. When
tracker updates are enabled, the displayed resolved scientific document is
also the input to tracing. Display ray and photon samples are obtained from
the existing scientific tracer; they are not simulated separately. The GUI
can launch the existing command-line script host and save integrated surface
power results. Script files run separately, not against unsaved GUI edits.

The reader adds OBJ, normal-map and expression surface support using the
existing mesh intersections, normal-map interpolation and Qt expression
engine. Scientific equivalence for these additional shape types is pending.
Relative OBJ paths are bound to their project directory. No change to the
established field benchmark or scientific reference is intended.

The unbuilt historical implementation remains a reference, not a fallback.
External terrain and tracker display assets, typed property editing, advanced
flux/analysis and full GUI scripting parity are still outstanding. Do not
claim final legacy source retirement or release readiness until these gaps,
large-field responsiveness and platform validation are addressed.

### Graphical authoring and incident flux (candidate)

The World, Resources and Scene panel and parameter/value inspector now operate
on the validated native document. Component fields are parsed by the existing
project reader, and direct component edits retain the unrelated authored data.
Double-click a parameter to open its component form; the Resources tab is a
read-only geometry inventory. Undo and redo retain bounded authored revisions.
The solar position calculator uses the existing solar algorithm and UTC input.

The incident flux dialog consumes real hits from the same ScientificRayTracer
execution, not a second trace or rendered shadows. The shared UV accumulator
uses the existing faceted cell areas; its hit count must equal the corresponding
oriented incident tally. The initial dialog accepts analytical planar,
parabolic, elliptic and hyperbolic surfaces with rectangular profiles only.
The TSV contains the unsmoothed computed matrix. Full legacy analysis,
file-backed terrain, tracker display assets and shared-definition editing
remain outstanding. Windows and cross-platform acceptance are pending.


### Independent structural authoring (candidate)

The native editor supports rename, move to another group, sibling order and
standalone ASCII component exchange. The scientific layout resolves all
selected operands together, and the same interpreter validates the candidate
before publication. Node and descendant aperture exclusions are remapped
by exact path segments; deleting an occurrence removes its exclusions.
Changing the parent retains the authored local pose, so the resulting world
pose is composed from the new parent. Shared/ambiguous occurrences, cycles,
duplicate siblings and moves within or between tracker-bearing child lists
are rejected. Independent component exchange does not clone shared definitions
implicitly; relative OBJ paths require the same asset directory. Use Move
rather than Cut/Paste when an existing aperture exclusion should follow a node.

The GUI supplies window/splitter persistence and the existing scientific
execution configuration's aperture-grid dimensions in its trace dialog.
No change to the physical model, random sequence, simulation executor or
Filament bridge ABI is intended. The preceding revision passed the
three-platform CI; the new revision needs its own build, regression and
interactive validation. See gui-functionality-parity.md for unresolved
product capabilities.


### Native inspector and application startup (candidate)

The existing ComponentDialog and parameter tree now consume effective values
from the native scientific project reader. A shared default catalog supplies
the reader's fallback field values and the UI's display; it does not rewrite
omitted fields in saved project text. Authored values override defaults.
The existing numeric parser preserves unit suffixes and float storage
semantics. Nested scalar edits, enum selection and vector text edits use
the same detached component parser and validated document transaction as
full component edits; changes remain undoable. The original splash widget
and Examples icon are reused without Coin or SoQt. No ray propagation
algorithm is changed. The full existing native suite, exact reference field
and visual acceptance are pending for this revision.
