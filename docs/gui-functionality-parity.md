# Tonatiuh++ GUI functionality comparison

**Scope:** source-level comparison of the last Coin3D/SoQt desktop implementation
retained in this repository against the Qt/Filament desktop candidate (after the
symbolic inspector/flux patch and the multi-selection patch). This is an
inventory of user-visible behavior and scientific contracts, not a count of
classes or of tests. "Restored" means implemented in the candidate, not passed
on Windows, Linux or macOS. "Partial" means a materially reduced or changed
workflow. "Missing" means there is no equivalent active GUI operation identified.
"Not a requirement" means a historical internal/development facility or an
inactive UI entry, not a feature to reproduce without a use case. Historical
scientific regressions remain valuable even though their Coin-specific drivers
are no longer active.

## 1. Projects, application and files

| Function in Coin version | Qt/Filament candidate | Difference / required action |
|---|---|---|
| New project and standard authored root | Available | Same native file format and empty scene. |
| Open saved .tnhpp with unsaved-change prompt | Available for supported grammar | Validate remaining historic asset and array cases; reject unsupported files clearly. |
| Save, Save As, original extension | Available | Transactional native writer; external asset relocation remains constrained. |
| Reopen current project (Ctrl+Alt+O) | Restored | Reload after unsaved-change confirmation. |
| Open Recent, persist file list | Restored | Ten recent paths, separate native QSettings namespace; no old preference import. |
| Open Recent chooser shortcut | Partial | Menu available, old Ctrl+Shift+O chooser not restored. |
| Project window modified marker | Available | Preserved. |
| Open examples | Available | Existing installed data paths. |
| Drag file onto application window | Missing | Accept project and script URLs with normal discard semantics. |
| Window size, dock/splitter settings, startup preferences | Partial | Default layout; recent paths persistent. Restore safe window/layout preferences. |
| Quit, unsaved edits warning | Available | Also blocks exit while tracing/scripting. |
| App icon, project branding, About, documentation | Available | Original Qt assets; installed help must be present. |
| Installer Framework update check and launch | Available | Existing Qt update service; platform package validation still required. |
| Startup splash/status/help scripts | Partial | Status and documentation exist; dedicated script examples chooser/splash not restored. |
| Preferences and menu access | Partial | Original preference action is declared, check active settings before reproducing; native backend is an environment option. |
| Node export/import (.tnhpp subtree) | Missing | Implement portable validated subtree format and asset-base behavior; do not silently flatten links. |

Sources: `source/application/main/MainWindow.ui`, `MainWindow.cpp`
(`SetupTriggers`, `fileOpen`, `fileReopen`, `nodeExport`, `nodeImport`,
`readSettings`, `writeSettings`, `dragEnterEvent`, `dropEvent`);
`source/application/native_gui/main.cpp` (`openPath`, `saveTo`,
`rememberRecent`, `canDiscard`, `checkUpdates`).

## 2. Symbolic scene, selection and editing

| Function in Coin version | Qt/Filament candidate | Difference / required action |
|---|---|---|
| World / Resources / Scene tabs | Available | Resources is a read-only geometry-type inventory, not shared-definition editing. Original Resources tab had little content. |
| World objects and icons | Available | Location, Sun, Air, Terrain, Camera. |
| Scene hierarchy, group/surface/tracker icons | Available | Uses scientific occurrence order rather than Coin objects. |
| Scene filter/search | Available | Case-insensitive name filtering and ancestor expansion. |
| Selection from tree and 3D | Available | Viewport picks surface occurrences; tree can select groups. |
| Ctrl-click toggle in tree | Restored | Qt extended row selection. |
| Shift-click range in tree | Restored | Qt extended row selection. |
| Ctrl-click toggle in viewport | Restored | Click threshold distinguishes the existing Ctrl-drag camera rotation. |
| Ordinary click replaces selection; empty click clears | Restored | Ctrl-click empty space preserves selection, as before. |
| Multi-object 3D highlighting | Restored | Union of selected occurrence descendants sent once to Filament; no duplicate IDs for overlapping groups. |
| Selected-group highlighting | Available | Descendant optical surfaces highlighted. |
| Disable ambiguous property/structure edits for multi-selection | Restored | Selection count and distinct surface count displayed. The old GUI also disabled these operations for multiple selections; batch mutation is not a parity requirement. |
| Selection retention after scene edits | Improved | Surviving unambiguous paths retained; hidden filtered rows cease to be selection targets. |
| Collapse all / expand hierarchy | Available | Context commands and standard tree expand/collapse. |
| Add group | Available | Unique authored child identifiers. |
| Add analytical surface | Available | Supported geometry and profile; dialog defaults. |
| Add tracker | Partial | Insert disabled tracker, edit typed joints and target before enabling; no external display mesh. |
| Add array (TArrayKit) | Missing | Requires authored array semantics and resolved occurrence placement, not duplicating independent geometry or faking a renderer-only array. |
| Rename tree node | Missing | Must preserve references, disabled-aperture paths and occurrence identity; cannot be a cosmetic tree rename. |
| Cut | Restored | Single occurrence, validates removal before changing internal clipboard. |
| Copy independent occurrence | Available | Unique subtree only; shared subtrees rejected. |
| Paste independent occurrence | Available | Copy into a group, user chooses unique name; asset-base checks still needed for cross-file copy. |
| Paste Link / shared occurrence | Missing | Reader understands supported DEF/USE; editing and generating links safely remains outstanding. |
| Delete occurrence | Available | Confirmation; shared or ambiguous references rejected. |
| Undo and redo | Available | Bounded authored revisions rather than QUndoStack commands; scientific and presentation state reconstructed. |
| Named undo history / history clearing | Missing | Restore operation metadata and history chooser; do not create a second editing authority. |
| Drag/drop move and copy, change sibling ordering | Missing | Transactional structural move/copy with cycle prevention, reference/path remapping and undo. |
| Context-sensitive insert and component menu | Partial | Menu and toolbar, single-selection restriction; not every action is type-sensitive. |
| Node parameter/value inspector | Partial | Nested component forms on double-click, not old inline delegates; omitted values marked Default. |
| Inline numerical, vector and enum editing | Partial | Typed forms available; restore keyboard-friendly inline editors with actual resolved default values. |
| Node name and full occurrence path display | Partial | Tree label and tooltip, no native rename field. |
| Interactive 3D translate/rotate/scale manipulators | Missing | Replace Coin draggers with a Filament/Qt visual gizmo editing authoritative transforms. No requirement to reproduce all six Coin-specific widget classes. |
| Script-driven tree selection and node operations | Partial | Native CLI APIs only; not live GUI selection. |

Sources: `SceneTreeView.cpp`, `SceneTreeModel.cpp`, `SceneFilter.cpp`,
`MainWindow.cpp` (`refreshSceneSelection`, `applyScenePick`,
`ChangeNodeName`, `InsertArray`, `PasteLink`, `onNodeDragAndDrop`,
`ShowMenu`, `StartManipulation`, `FinishManipulation`), `commands/`,
`parameters/`; candidate `main.cpp`, `SceneSelection.h`,
`ComponentDialog.cpp`, `NativeProjectEditor`, `ScientificProjectReader`.

## 3. World, optical models and presentation

| Function in Coin version | Qt/Filament candidate | Difference / required action |
|---|---|---|
| Geographic latitude/longitude/name | Available | Native world fields, typed dialog. |
| Solar position azimuth/elevation/DNI | Available | Shared authored SunPosition. |
| Solar calculator date/time/location | Partial | Existing sunpos calculation and explicit UTC; old world map, graphical sun positions and time controls not restored. |
| Sunshape pillbox, Gaussian, Buie | Available in supported native grammar | Same numerical models; verify UI fields against fixtures. |
| Sun aperture exclusions | Partial | Authored excluded paths via form; old interactive selection workflow and rename consistency absent. |
| Air vacuum, exponential, Mirval, polynomial | Available in supported grammar | Scientific attenuation distinct from illustrative Filament haze. |
| Terrain grid size, subdivisions, fill, grid | Available | Display-only terrain; scientific ground requires authored optical surface. |
| File-backed terrain | Missing | Native GUI currently rejects external terrain. Restore loading, scale and orientation; do not invent terrain geometry. |
| Camera authored position, rotation, angle, projection, ortho height | Available | Store current camera and saved view. |
| Planar, sphere, cylinder, cone, cube, parabolic, elliptic, hyperbolic | Available for supported geometry/profile combinations | Some capped/nonrectangular combinations explicitly rejected by presentation. Validate optical and displayed geometry separately. |
| Mesh / OBJ, expression XYZ/Z, normal map | Partial | Native reader supports finite supported assets/expressions; geometry and independent external asset equivalence needs coverage. |
| Rectangular, box, circular, regular polygon, triangle, polygon profiles | Available for supported combinations | Presentation limits and tessellation constraints; more validation needed. |
| Absorber, specular, Fresnel unpolarized, rough, virtual, transparent | Available for supported authored models | Single scientific tracer, not Filament materials. |
| Diffuse, ambient, specular, emissive, shininess, opacity, reverse normals | Partial | Typed form and diffuse color picker; appearance is physically based approximation, not identical Coin lighting. |
| Tracker one-axis, two-axis, drives, local/global aiming | Available for supported scientific inputs | Native resolved placements shared between trace and display when updates enabled. |
| Trackers' mechanical graphical mesh | Missing | External tracker display asset currently rejected. |
| Discover/load runtime plugin factories, user-provided components | Missing | Built-in supported models only; design a Coin-free extension API if needed. Avoid relinking legacy Coin plugins. |
| Shared authored geometry/material resources | Partial | Read supported existing reuse and render instanced surfaces; editing references/owners remains restricted. |

Sources: `kernel/scene`, `kernel/shape`, `kernel/profiles`,
`kernel/material`, `kernel/trackers`, `calculator/SunCalculatorDialog`,
`main/PluginManager`, `plugins/`; candidate `ScientificProjectReader.cpp`
(`interpret`, `presentation`), `NativePresentation.cpp`,
`ComponentDialog.cpp`, `ScientificDocument`, `ScientificLayout`.

## 4. 3D viewport

| Function in Coin version | Qt/Filament candidate | Difference / required action |
|---|---|---|
| Perspective/orthographic camera | Available | Saved camera and projection switch. |
| Fit all, home/default, aim at selected | Available | Aim requires single selected occurrence (old behavior). |
| Cardinal, zenith, nadir, toward/from Sun directions | Available | Native camera math, including anchored keyboard variants. |
| Orbit, pan, rotate in place, anchored orbit and rotation | Available | Previous visual checks accepted; verify platform input and high DPI. |
| Cursor zoom, center zoom, recenter | Available | Existing navigation mapping. |
| Context menu and shortcuts | Available / partial | Core shortcuts restored; full old menu arrangement not identical. |
| Compass / geographic azimuth horizon, world axes | Available | Filament HUD, with earlier accepted visual corrections. |
| Selected surface local axes | Not confirmed active | Legacy action is defined but its handler is commented. Do not promise parity of an inactive handler; assess useful local axes with gizmos. |
| Material, wire/mesh, combined drawing style | Available | Native bridge style. |
| Quad view or multiple independent views | Missing | If retained as a user-facing feature, implement independent cameras with shared scene/selection; validate resource cost. |
| Terrain/grid toggle | Partial | via World properties; no equivalent dedicated quick view toggle. |
| Visible ray/photon overlays | Partial | Bounded sample of actual histories from first rays; legacy photon buffer offered more extensive visualization. |
| Visual Sun and atmosphere | Available / different | Procedural sky, reflective environment, illustrative haze; not a new atmospheric-science model. |
| Shadows and reflective appearance | Improved | Filament provides visual shadows and physically based materials; not scientific blocking or attenuation data. |
| Large-field performance | Pending | 70,000-mirror prototype responsive; current full native GUI editing and highlighting must be measured, including multi-selection. |
| Renderer selection, OpenGL/Vulkan/Metal | Available | Native backend option and staged module; Windows visual checks are not Linux/macOS evidence. |
| Screenshot of current viewport | Missing | Native-window capture should use actual rendered image, not unreliable QWidget capture. |

Sources: `GraphicView.cpp`, `GraphicRoot.cpp`, `OverlayNode.cpp`,
`MainWindow.cpp:on_actionQuadView_toggled/Screenshot`, `TCameraKit`;
candidate `main.cpp`, `experiments/renderer/embedded/Navigation.h`,
`experiments/filament/FilamentBackend.cpp`, `FilamentBridge.h`.

## 5. Scientific work and results

| Function in Coin version | Qt/Filament candidate | Difference / required action |
|---|---|---|
| Ray tracing on current scene, including unsaved edits | Available | Single NativeScientificSession over immutable in-memory document. |
| Parallel deterministic ray propagation and seed selection | Restored | Full unsigned 32-bit fixed-seed range or the historical automatic seed policy. |
| User-configurable rays and Sun aperture grid | Partial | Ray count selectable; aperture grid uses defaults in GUI. Restore width/height controls. |
| Tracker update prior to tracing | Available | Explicit update action and same displayed resolved placements. |
| Progress and cancel | Partial | Cancel action and status message; no full progress dialog or detailed per-chunk progress. |
| Photon buffer size, append, new/construction settings | Missing / partial | Native File export available; no matching buffer controls or append visualization workflow. |
| Photon exporter choice and output directory | Partial | Native file exporter, fresh directory. Legacy plugin factory choices not ported. |
| Choose photon-export surfaces | Restored | All traceable surfaces or distinct selected group descendants; native session validates paths. |
| Coordinate format (local/global), surface ID/side, prev/next fields | Partial | Existing native writer supports a defined subset; old export configuration dialog not reproduced. Validate exact file contract. |
| Tracing rays without exporting photons | Available | Existing native scientific executor. |
| Integrated surface power analysis selection (front/back, groups) | Restored / partial | Dedicated action traces distinct selected optical descendants, explicit front/back/both. No editable persistent target-list/job composer yet. |
| Incident, absorbed, reflected, transmitted power | Available | Actual scientific counts normalized by shared power per ray. |
| Power result table, filter, sort, multi-row copy | Restored | Reuses original Coin-independent result model/proxy and TSV copy helper. |
| Power result JSON/CSV files | Available | Shared file service; save completed results to new directory. |
| Load/save power-analysis job and replay | Partial | Native CLI job input/output exists; original GUI job editor and folder opening absent. |
| Flux target surface and side | Partial | Selected single analytical surface; legacy separate target chooser allowed more shape types. |
| Flux grid resolution, calculations and heatmap | Available for supported rectangular profiles | Uses actual hits and existing cell-area routine; compares incident count prior to publication. |
| Flux sphere/cylinder and nonrectangular profiles | Missing / partial | Legacy dialog allowed these supported shape types and bounding rectangles. Validate correct UV/area/trim behavior before enabling; do not silently misnormalize. |
| Flux cumulative append | Missing | Requires exact ray/power weighting semantics, not averaging heatmaps. |
| Flux min/max, integrated power, grid-average | Available | Same grid statistics; faceted cell areas explicitly retained. |
| Max flux coordinate, U/V slice graphs, zoomable chart | Partial / missing | Heatmap and grid bounds only; restore coordinates, slices and interactive plot. |
| Flux TSV matrix | Available | Same writer, full precision rows. |
| Flux coordinate TSV and unit conversions | Missing | Restore only with correct parameter units; old generic U/V meter label is not valid for angular surfaces. |
| Assessing interception (script FindInterception) | Missing in native live GUI | Migrate numerical contract, not Coin API. |
| Development tests A/B/C, hidden test-specific controls | Not a requirement | Do not put test harnesses into product. Keep assessment external to production. |

Sources: `run/RayTracingDialog.ui/.cpp`, `FluxAnalysisDialog`,
`FluxAnalysis`, `SurfacePowerDialog`, `SurfacePowerResultsModel.h`,
`MainWindow.cpp:RunCompleteRayTracer/RunFluxAnalysisDialog/
RunSurfacePowerDialog`, `script/ScriptInterceptionService`;
candidate `NativeScientificSession`, `ScientificTraceExecutor`,
`TraceResult`, `SurfacePowerFiles`, `FluxGridAccumulator.h`,
`FluxDialog.cpp`, `main.cpp`.

## 6. Scripting

| Function in Coin version | Qt/Filament candidate | Difference / required action |
|---|---|---|
| Script editor, line numbers, syntax highlight | Restored | Reuses existing CodeEditor, LineNumbers, SyntaxHighlighter. |
| New/open/save/save as script | Restored | UTF-8 editor with atomic save and unsaved change prompt. |
| Run script and see output | Available | Native CLI process with log/cancel; editor saves before running. |
| Script examples and documentation | Partial | General installed help and examples; dedicated script browser absent. |
| Execute against current live application document | Missing | Process isolation does not expose unsaved GUI edits or update GUI. Explicitly label current behavior. |
| Create nodes/shapes/trackers, get/set parts, rename, copy, delete, paste/link | Partial | Native CLI routes supported transform/body/file operations; legacy NodeObject and complete editing API unavailable. |
| Read/write data, print, benchmark, validate project | Available for native supported scripts | Qt script host. |
| Trace, power analysis, async cancellation | Available in supported native API | Preserve scientific output and errors; not legacy GUI facade parity. |
| GUI screenshot, selection, interception overlay, script flux | Missing / partial | Requires GUI-native script service and supported flux/interception APIs, not copying Coin adapter. |
| Open/save native scene scripts, photon export controls | Partial | Supported file-based natives; inspect old scripts for unsupported API calls and migrate deliberately. |

Sources: `script/ScriptWindow.ui/.cpp`, `NodeObject.h/.cpp`,
`GuiScriptFacadeBridge.h`, `ScriptSceneServices`, `ScriptRayTracer`,
`tonatiuh_script.h`; candidate `HeadlessScriptHost.h/.cpp`,
`ScriptEditorDialog`, `main.cpp`.

## 7. Implementation and acceptance plan

**This patch:** restore multi-selection and selection-safe command behavior;
preserve distinct occurrence IDs when parent and child overlap; integrated
power selection with oriented sides, full portable seed range and selected photon-export surfaces, and reused sortable/filterable results
table; cut; recent/reopen; restore original script text editor; maintain
documentation and extend existing native presentation test. No new dependency,
scientific algorithm, renderer ABI or test framework.

**Remaining consolidated product work (not accepted as implemented):**

1. Complete intuitive scene authoring: rename with reference/path consistency,
   node import/export, independent and linked references, array creation,
   structural drag/drop and history, inline parameter editing and transform gizmos.
2. Complete scientific and graphical asset parity: external terrain and tracker
   meshes, supported historical assets, model/extensibility policy, UI defaults.
3. Complete analysis and trace controls: native target chooser/job composer,
   full seed and aperture grid controls, photon export options, flux shape/UV
   coverage, slices/export and cumulative analysis with scientific verification.
4. Complete script parity: live document scripting and old supported APIs on the
   native editor/session; do not maintain a second ray tracer or independent
   authoritative scene. Screenshot and intersection overlays.
5. Finish desktop behavior and acceptance: preferences, file drop, multi-view
   decision, performance on real fields, high DPI and Linux/macOS packages.

For acceptance compare the actual workflow to this inventory, not only the
native CTest count. The current native suite is much smaller than the historical
suite; preserve independent scientific evidence and relevant migrated contracts.
The full Windows build and native tests, direct visual checks, and cross-platform
CI remain required. Avoid repeated manual per-item rituals: use a consolidated
end-to-end field editing, selection, trace, flux and script workflow with the
existing external tests and exact scientific reference.

### Cross-platform integration

The ordinary CI builds the native application with the verified official Filament
runtime on Windows, Ubuntu 26.04 and macOS 26 (arm64), using Qt 6.10.1 for both the application and bridge.
The previous macOS failure was a Qt 6.6.3 AGL framework link dependency
missing from the macOS 26 SDK, not a scientific computation failure.
The newer Qt kit resolves the obsolete-framework failure without pinning an
older Xcode SDK. The first combined run (#53158498708) passed Windows and
macOS Filament checks, but exposed an ambiguous scientific/visual occurrence
ID in the GUI flux action and a Linux Qt timer binary-interface mismatch.
The corrections retain scientific ID numbering and the viewer timeout.
The workflow runs both existing
display-free suites, checks that the staged bridge and all five materials match
the build outputs, loads that staged bridge with the existing ABI test, and
inspects binary dependencies for Coin/SoQt. This is not a GPU rendering or GUI
acceptance test. Run the workflow explicitly on the development branch before
merging; no installer publication is enabled by this change.
