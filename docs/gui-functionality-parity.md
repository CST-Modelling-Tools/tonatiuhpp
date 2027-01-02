# Tonatiuh++ GUI functionality comparison

**Scope:** source-level comparison of the last Coin3D/SoQt desktop implementation
retained in this repository against the Qt/Filament desktop candidate (after the
automatic tracker and cumulative flux correction, with Windows staged installation and named-component editing accepted). This is an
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
| Reopen current project (Ctrl+Alt+O) | Deliberately removed | Open Recent or Open provides reopening with the same unsaved-change protection; no separate disabled command. |
| Open Recent, persist file list | Restored | Ten recent paths, separate native QSettings namespace; no old preference import. |
| Open Recent shortcut | Restored, validation pending | Ctrl+Shift+O opens the recent-project menu; original icon, numbered entries and path tooltips. |
| Project window modified marker | Available | Preserved. |
| Open examples | Restored, validation pending | Both .tnhpp projects and .tnhpps scripts appear by default, using installed data paths; scripts open for editing without running automatically. File/Open uses the same filters and suffix dispatch. |
| Drag file onto application window | Partial | Project and script drops onto Qt window now share File/Open dispatch; native viewport drops remain unverified. |
| Window size, dock/splitter settings, startup preferences | Partial | Geometry and both splitter states persisted in native QSettings; dock and other startup preferences remain. |
| Exit, unsaved edits warning | Available | Standard quit shortcut and icon; also blocks exit while tracing/scripting. |
| App icon, project branding, About, documentation | Available | Original Qt assets; installed help must be present. |
| Installer Framework update check and launch | Available | Existing Qt update service; platform package validation still required. |
| Startup splash/status/help scripts | Partial | Original Qt splash and Examples icon restored (validation pending); dedicated script examples chooser remains. |
| Preferences and menu access | Partial | No inactive Preferences action; original declaration had no connected handler. Native backend is an environment option. |
| Node export/import (.tcmp subtree) | Implemented, validation pending | Standalone Inventor ASCII supported node; independent export; relative OBJ paths must retain their asset base. Unsupported/shared definitions are not silently flattened. |

Sources: `source/application/main/MainWindow.ui`, `MainWindow.cpp`
(`SetupTriggers`, `fileOpen`, `fileReopen`, `nodeExport`, `nodeImport`,
`readSettings`, `writeSettings`, `dragEnterEvent`, `dropEvent`);
`source/application/native_gui/main.cpp` (`openPath`, `saveTo`,
`rememberRecent`, `canDiscard`, `checkUpdates`).

The native splash now uses the main window's restored monitor and center, rather than always using the primary display. Validate restored normal/maximized placement with an external monitor, including after disconnecting it.

The main menu restores the compact File, Edit, Run and Help entries, with title-case labels, original action icons and familiar shortcuts where supported. World parameters remain in the World tab; the View menu retains grouped rendering and camera controls. Paste Surface Link, Make Linked Surface Independent, and Create Optical Array from Copy now have bounded native semantics; validation pending.

## 2. Symbolic scene, selection and editing

| Function in Coin version | Qt/Filament candidate | Difference / required action |
|---|---|---|
| World / Resources / Scene tabs | Available | Resources is a read-only geometry-type inventory with original geometry icons, not shared-definition editing. Original Resources tab had little content. |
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
| Selection retention after scene edits | Improved | Surviving unambiguous paths and expanded branches retained; hidden filtered rows cease to be selection targets. |
| Collapse all / expand hierarchy | Available | Context commands and standard tree expand/collapse. |
| Add group | Available | One-click insertion, sibling-unique Node/Node_1 names, selected parent retained. |
| Add analytical surface | Available | One-click default planar surface, Shape/Shape_1; choose geometry and profile directly in the parameter/value inspector. |
| Add tracker | Partial | One-click disabled tracker with default armature; configure joints and target before enabling; no external display mesh. |
| Add array (TArrayKit) | Partial | Create Optical Array from Copy creates independent scientific occurrences; the historic display-only TArrayKit is not imported. |
| Rename tree node | Implemented, validation pending | Double-click or F2 inline rename; transactional independent rename, exact descendant aperture paths remapped; selection and undo retained. Shared/ambiguous definitions rejected. |
| Cut | Restored | Single occurrence, validates removal before changing internal clipboard. |
| Copy independent occurrence | Available | Unique subtree only; shared subtrees rejected. |
| Paste independent occurrence | Implemented, validation pending | Copy into a selected group, automatically retain source name or choose a sibling-unique suffix; relative OBJ assets must retain their source directory. |
| Paste Link / shared occurrence | Partial | Paste Surface Link and Make Linked Surface Independent support named surface definitions; general shared group/definition editing remains outstanding. |
| Delete occurrence | Implemented, validation pending | Confirmation; shared or ambiguous references rejected; removed occurrence exclusions deleted transactionally. |
| Undo and redo | Available | Bounded authored revisions rather than QUndoStack commands; scientific and presentation state reconstructed. |
| Named undo history | Implemented, validation pending | History chooser restores a selected authored revision using the same bounded undo/redo stacks. History resets on opening/new project. |
| Drag/drop move and copy, change sibling ordering | Partial | Move to group and move sibling up/down commands; local transform retained, cycles, duplicate names, shared definitions and tracker-bearing lists rejected. Single-occurrence structural drag/drop shares these transactional operations; copying/moving multiple objects by drag is not implemented. |
| Context-sensitive insert and component menu | Implemented, validation pending | Group-only insertion/import, shared Cut/Copy/Paste/Delete actions, type-sensitive commands and original icons. Component fields in the parameter inspector, not the global Edit menu. |
| Node parameter/value inspector | Improved, validation pending | Effective native values, including omitted defaults; single-click editing, visible dropdown indicators, original friendly component names and artwork for all 34 supported types, and retained expansion, active field and scroll position. A full component form remains for complex fields. Geometry type changes reset the profile to the original geometry-specific default; profile type changes preserve the original bounding-domain conversion rules. |
| Inline numerical, vector and enum editing | Partial | Single-click inline scalar/vector text and enum dropdowns with actual effective values, plus F2 editing; dedicated vector/color widgets and list editing remain in component forms. |
| Node name and full occurrence path display | Implemented, validation pending | Tree label, tooltip and F2 rename for independent occurrences. |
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
| Solar calculator date/time/location | Available with differences | Existing sunpos calculation, world map, UTC controls and horizontal/equatorial plots; historical interactive 3D diagrams not reproduced. |
| Sunshape pillbox, Gaussian, Buie | Available in supported native grammar | Same numerical models; verify UI fields against fixtures. |
| Sun aperture exclusions | Available | Tree-based Add/Remove and authored paths; rename, move and delete keep paths consistent. |
| Air vacuum, exponential, Mirval, polynomial | Available in supported grammar | Scientific attenuation distinct from illustrative Filament haze. |
| Terrain grid size, subdivisions, fill, grid | Available | Display-only terrain; scientific ground requires authored optical surface. |
| File-backed terrain | Missing | Native GUI currently rejects external terrain. Restore loading, scale and orientation; do not invent terrain geometry. |
| Camera authored position, rotation, angle, projection, ortho height | Available | Store current camera and saved view. |
| Planar, sphere, cylinder, cone, cube, parabolic, elliptic, hyperbolic | Available for supported geometry/profile combinations | Some capped/nonrectangular combinations explicitly rejected by presentation. Validate optical and displayed geometry separately. |
| Mesh / OBJ, expression XYZ/Z, normal map | Partial | Native reader supports finite supported assets/expressions; geometry and independent external asset equivalence needs coverage. |
| Rectangular, box, circular, regular polygon, triangle, polygon profiles | Available for supported combinations | Presentation limits and tessellation constraints; more validation needed. |
| Absorber, specular, Fresnel unpolarized, rough, virtual, transparent | Available for supported authored models | Single scientific tracer, not Filament materials. |
| Diffuse, ambient, specular, emissive, shininess, opacity, reverse normals | Partial | Typed form and diffuse color picker; appearance is physically based approximation, not identical Coin lighting. |
| Tracker one-axis, two-axis, drives, local/global aiming | Available for supported scientific inputs | Native resolved placements shared automatically between trace and display; disabled trackers retain authored placements. |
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
| Visible ray/photon overlays | Implemented, validation pending | Ordinary Run collects actual histories independently of prior overlay visibility and enables rays on successful completion. Screen rays defaults to 1000; limited to first 10,000 rays and 65,536 positions. No synthetic optical paths. |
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
| User-configurable rays and Sun aperture grid | Implemented, validation pending | Reuse original RayTracingDialog.ui Parameters/Format form with rays, screen rays, fixed seed toggle, and X/Y divisions (1–4096); persist values. |
| Tracker update prior to tracing | Available | Automatic on scene publication (including opening, sun/aim edits and field creation); tracing uses the displayed revision. |
| Progress and cancel | Implemented, validation pending | Qt progress dialog reads the existing scientific future progress, supports cancellation; completed ordinary trace displays status and rays without a modal analysis result. Preparation remains synchronous. |
| Photon buffer size, append, new/construction settings | Partial | New replaces screen sample; Screen Append retains independent sampled histories within the 65,536-position cap. File append and full legacy buffer size remain unsupported. |
| Photon exporter choice and output directory | Implemented, validation pending | Screen/File in the original Output group; File directory, basename and segment size with existing safety checks. No extra export command. Third-party Coin exporter factories need migration. |
| Choose photon-export surfaces | Restored | All unambiguous traceable surfaces or distinct selected group descendants; shared native tree chooser. Native session validates paths. |
| Coordinate format (local/global), surface ID/side, prev/next fields | Partial | Original Format tab drives existing native file writer, including chosen surfaces. Previous/next links explicitly disabled. Validate exact file contract. |
| Tracing rays without exporting photons | Implemented, validation pending | Normal Ray Tracing is not ISPA regardless of selection. Uses same scientific session and renders real sampled histories; separate analysis actions alone open their results. |
| Integrated surface power analysis selection (front/back, groups) | Implemented, validation pending | Persistent modeless composer, add selected front/back independently, remove/clear targets, reject stale/ambiguous targets. |
| Incident, absorbed, reflected, transmitted power | Available | Actual scientific counts normalized by shared power per ray. |
| Power result table, filter, sort, multi-row copy | Restored | Reuses original Coin-independent result model/proxy and TSV copy helper. |
| Power result JSON/CSV files | Available | Shared file service; completed runs archive results and job to the explicitly selected new directory. |
| Load/save power-analysis job and replay | Implemented, validation pending | Open/save job for matching scene, open result folder; in-memory descriptors explicitly not independently replayable. |
| Flux target surface and side | Implemented for supported shapes | Select eligible surface from tree or preselected scene occurrence; explicit front/back. |
| Flux grid resolution, calculations and heatmap | Available for supported rectangular profiles | Uses actual hits and existing cell-area routine; compares incident count prior to publication. |
| Flux sphere/cylinder and nonrectangular profiles | Partial | Rectangular spherical and uncapped cylindrical UV domains use the existing faceted areas with angular cells at most 30 degrees. Clipped and capped domains remain unsupported. |
| Flux cumulative append | Windows visual and automated acceptance passed | Appends raw compatible UV counts, normalizes by total primary rays, advances to unused seeds and resets incompatible series. |
| Flux min/max, integrated power, grid-average | Available | Same grid statistics; faceted cell areas explicitly retained. |
| Max flux coordinate, U/V slice graphs, zoomable chart | Implemented, validation pending | Peak cell center, U/V slice curves with crosshairs, heatmap zoom and pan. |
| Flux TSV matrix | Available | Same writer, full precision rows. |
| Flux coordinate TSV and unit conversions | Partial | Coordinate TSV and slices use metres for length coordinates and radians for angular coordinates; other unit conversions remain open. |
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
| Script editor, line numbers, syntax highlight | Restored; non-modal correction pending visual validation | Reuses existing CodeEditor, LineNumbers, SyntaxHighlighter; original File and Run menus and artwork, compact toolbar, resizable local output pane. The reusable non-modal editor allows main-window interaction without closing the script. |
| New/open/save/save as script | Restored | UTF-8 editor with atomic save and unsaved change prompt. |
| Run script and see output | Restored, validation pending | Ctrl+R runs current editor text without saving or closing; output and errors remain in the editor, with Stop available during execution. Native CLI receives UTF-8 through stdin with the source path for relative resolution. |
| Script examples and documentation | Restored, validation pending | Help/Examples lists project and script examples; selected scripts load into the existing editor. No automatic execution; current editor text can run without rewriting the source. |
| Execute against current live application document | Implemented, validation pending | Current authored bytes and asset directory are transferred to the native CLI; only a successfully completed, validated revision is published if the main document still matches the input revision. Stopped scripts cannot publish, and competing script/trace launches are rejected. |
| Create nodes/shapes/trackers, get/set parts, rename | Implemented, validation pending | Restores legacy NodeObject factories, Clear/InsertScene/getScene/getRoot, typed component and world edits against the native document. Shared detached armatures retain DEF/USE; edits of already-shared authored definitions are rejected. The unmodified Fresnel example is included in validation. |
| Read/write data, print, benchmark, validate project | Available for native supported scripts | Qt script host. |
| Trace, power analysis, async cancellation | Available in supported native API | Preserve scientific output and errors; not legacy GUI facade parity. |
| Interception and script flux | Implemented for scientific output, validation pending | Existing numerical session, oriented incident counts, native UV binning and TSV writer. GUI ray visualization for FindInterception(show=true) remains missing; it fails explicitly. |
| Open/save native scene scripts, photon export controls | Partial | Legacy Run and File column/coordinate/surface/segmentation controls use the existing native writer. No append, previous/next links or exact legacy GUI buffer sizing yet. |

Sources: `script/ScriptWindow.ui/.cpp`, `NodeObject.h/.cpp`,
`GuiScriptFacadeBridge.h`, `ScriptSceneServices`, `ScriptRayTracer`,
`tonatiuh_script.h`; candidate `HeadlessScriptHost.h/.cpp`,
`ScriptEditorDialog`, `main.cpp`.

## 7. Dialog-by-dialog source acceptance audit

The maintainer must not be the primary discoverer of missing GUI functions.
A successful numerical or headless CTest run is not evidence that a dialog,
its interaction semantics, or its results workflow match the old application.
Compare the original Designer forms *and* connected handlers, including
programmatically constructed dialogs. Preserve original Qt forms, widgets,
icons and behavior where possible; adapt data bindings to the native
document/session. Mark unimplemented controls explicitly rather than
relabeling a reduced replacement as complete.

| Original form / workflow | Source comparison and unresolved behavior | Disposition |
|---|---|---|
| MainWindow.ui | Original menus/toolbars, tabs, tree and inspector reviewed; bounded native optical array, surface link/unlink and drag/drop now implemented; manipulator and component factory parity remain open. | Open: scene authoring and document identity. |
| ContainerViewer.ui | Form has Add/Delete viewer controls; no active corresponding native container. Inspect actual old viewer activation rather than equating a declared action with a user feature. | Open: multi-view design/activation. |
| UndoView.ui | Named history chooser restores authored revision or clears history without changing authored content. | Source-ready; different from live QUndoStack list. |
| ParametersEditor.ui and ParametersDelegate | Original field delegate, type icons and complex parameter editing; native inspector now exposes effective defaults, dropdowns and forms. Dedicated vector/color/list editing not identical. | Open: field-by-field editable values and cancel semantics. |
| RayTracingDialog.ui / RunCompleteRayTracer | Found unwanted ISPA on selected surface and no default ray capture. Original form now reused: Parameters, Format, screen rays, seed, aperture grid, Screen/File, fresh File options, Add/Delete surfaces; ordinary trace never implicitly runs ISPA. Original progress/cancel restored via the native future; no invented ray geometry. Screen Append supports unused seeds and unchanged scene; file append and previous/next identifiers remain unsupported. | Correction source-ready; runtime not yet verified. |
| SelectSurfaceDialog.ui | Native scene-tree selector for photon export, flux and aperture exclusions; trace targets must have unique occurrence paths. | Source-ready; former Light subtree is not reproduced. |
| FluxAnalysisDialog.ui | Old target selector, side, ray count, Append, U/V divisions, Run, statistics with peak coordinates, cross-section X/Y controls, interactive plots and length/power unit export lived in one dialog. Native persistent window restores target, run, statistics, peak coordinates, cross-sections, map navigation and TSV. | Source-ready for supported rectangular length/angular domains and compatible cumulative analysis; further unit conversions and clipped domains remain open. |
| SurfacePowerDialog.cpp (ISPA) | Old non-modal Selection/Last result tabs, add selected front/back sides independently, remove/clear targets, ray count/seed/tracker setting, browse output, load/save experiment, Run, sort/filter/copy/reset/open result folder. Native restores the modeless job composer and shared results model/file service; tracking follows the displayed scene automatically. Stored-placement jobs require explicit confirmation before conversion in the GUI; the CLI retains the original policy. | Source-ready; validate a complete experiment lifecycle. |
| SunCalculatorDialog.ui | Old world map, calendar, UT/CT/zone, celestial and horizontal diagrams, live calculated position. Native restores original map and live calculated coordinates with UTC offset including date rollover. | Source-ready; new horizontal compass/equatorial coordinate plots use the same ephemerides (not the original interactive 3D diagrams). |
| SunDialog.ui | Old World/Sun double-click edits copied Sun parameters, calculator, sunshape intensity plot, tree-based aperture exclusions Add/Remove. Native staged model editor has a sunshape plot from the scientific distribution and tree-based exclusion Add/Remove. | Source-ready; calculator remains a separate Run action. |
| AirDialog.ui | Old World/Air double-click edits model and plots transmission (%) versus distance (m), commits on acceptance. Native staged model editor plots the authoritative transmission model versus distance, commits only on acceptance. | Source-ready. |
| ScriptWindow.ui | File/Run editor, source and output: native restores CodeEditor, Run without save, modeless editor and logging. Reopen and single-script file drop restored; legacy script About/Examples actions declared but not attached to its menu. | Correction source-ready; runtime/API and scene revision contracts still require acceptance. |
| AboutScriptDialog.ui | Legacy form and handler present but actions are not attached to ScriptWindow menu. Main Help remains available. | Not a proven active workflow; do not invent extra menus. |
| UpdateDialog.ui | Same Qt dialog and update service compiled in native GUI; installed update check still needs package evidence. | Reused, release validation open. |
| AboutDialog.ui | Same Qt dialog and original icon compiled in native GUI. | Reused; runtime check in consolidated acceptance. |
| HelpDialog.ui | Legacy source form exists but MainWindow uses online/documentation action, HelpDialog include is commented. Native documentation must resolve installed paths. | Not a separate active-dialog requirement. |
| NetworkConnectionsDialog.ui | Proxy settings form exists, but MainWindow declares an action with no connected handler found; native updater uses shared service. | Do not claim active legacy proxy dialog. |
| PhotonsFileWidget.ui | Original output directory/basename/segment controls, now mapped to native File options in reused ray dialog. | Correction source-ready; compare records and format. |
| ComponentHeliostatField wizard and input-table forms | Legacy dynamic component menu built from registered factories; native planar field creator accepts pasted local XYZ positions, common global aim and mirror properties. | Partial: original wizard options, per-heliostat specification, stored solved poses and installed component inventory remain open. |
| File open/save/recents/import/export/delete prompts, selection warnings, close and stop | Current handlers reviewed; preserve cancel without document mutation, safe paths and overwrite protection, selection identity and unsaved edits; script/editor modeless and viewport focus behavior require real interaction evidence. | Open: consolidated acceptance of action sequences. |

No widget-only source inspection can verify focus, rendering, file dialogs or
the installed application. Do not mark the remaining rows passed until they
are implemented and exercised on a Qt/Filament-capable desktop. Reuse existing
tests and external acceptance automation; avoid product testing hooks.
Treat the matrix as a development checklist, not a series of tasks handed
back to the maintainer. Batch fixes and then run a consolidated GUI workflow
and scientific/package regression, with no release until the outstanding
scientific/reference gates are also resolved.

## 8. Implementation and acceptance plan

**Previous consolidated patch:** restore multi-selection and selection-safe command behavior;
preserve distinct occurrence IDs when parent and child overlap; integrated
power selection with oriented sides, full portable seed range and selected photon-export surfaces, and reused sortable/filterable results
table; cut; recent/reopen; restore original script text editor; maintain
documentation and extend existing native presentation test. No new dependency,
scientific algorithm, renderer ABI or test framework.

**Current consolidated patch (validation pending):** independent rename, move to group, sibling order, component exchange and safe clipboard asset base; project-file drop, persisted window/splitters and ray/seed/aperture-grid settings. Moves preserve local transforms, not world placement across different parents. Move rather than cut/paste to preserve existing aperture exclusions. The existing native presentation test exercises the authored transactions without additional production instrumentation. Three-platform CI passed the preceding revision; it does not validate this patch.

**Consolidated follow-up (Windows automated acceptance passed; desktop correction pending):** Windows reported 51/51 active native CTests passed after the prior patch and include correction. This patch implements bounded linked surface insertion and unlink, single-node drag/drop, independent optical arrays, planar heliostat field generation, Screen ray sample append, cumulative flux for compatible runs, angular UV units and solar coordinate diagrams. The maintainer confirmed the Release build, all 51 CTests and exact native ten-million-ray grid. Visual review found repeated flux Run did not append: Append was initially unchecked and a repeated fixed seed was rejected. The correction enables Append after a successful run, advances to unused seeds, displays cumulative rays/hits and the last actual seed, and disables incompatible append when the target/side/grid changes. Maintainer confirmed all 51 CTests and the consolidated visual checks, including the flux correction and automatic tracker changes. No claim of full application parity is made.

**Staged installation follow-up:** editing a uniquely owned named (DEF) Sun must preserve its definition name and update the trackers automatically, without forcing a project rewrite or unlink. Named nested fields (such as SunPosition) retain their identity too. Components actually shared via USE remain protected. The existing native presentation regression covers these cases. All 51 Windows CTests, the staged installation's exact native ten-million-ray benchmark and the Christmas field visual validation passed. Same-revision Linux and macOS package validation remains pending.

**Remaining consolidated product work:**

1. General shared-definition/group editing, legacy display-array import, multi-node
   drag/drop, dedicated vector/color/list editing widgets and transform gizmos.
2. External terrain and tracker meshes, supported historical assets, model/extensibility
   policy and the broader original field wizard (including persisted solved poses).
3. Complete photon-file append/previous-next identifiers, clipped/capped flux domains
   and further units, and quantitative verification of angular and cumulative analysis.
4. Live scripting ray overlays, screenshot capture and intersection overlays.
5. Remaining preferences, multi-view, large-field responsiveness, high DPI,
   installation packages and historical regression coverage.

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


### M4.5 completion review

The latest Windows local acceptance covers automatic tracking and cumulative
flux. The active application and bridge build Qt/Eigen/Filament without
Coin3D/SoQt. A review of production packaging revealed that the older release
workflow still built compatibility dependencies, selected Qt 6.6.3 on Unix,
and blocked even manual package rehearsal; Linux Qt deployment and the macOS
file-open event/Info.plist integration were absent from the native target.
The corrective patch restores Qt-only relocatable ELF packaging, uses the
same Qt 6.10.1 and macOS 26 baseline as ordinary CI, consolidates only native
macOS runtime libraries with the existing bundle deployment tools, restores
native document-open dispatch (including script edit, not execution), and
uses X11/XWayland if available on Linux. Pure Wayland native-window support
remains outstanding. Package checks reject legacy runtime binaries; the
manual release workflow can build artifacts without publishing, while actual
tag-triggered publication remains blocked. These corrections require local
Windows and then same-revision Linux/macOS package validation.

The remaining product gaps above are real differences, not evidence that the
scientific solver should be duplicated or that all historical tools must
be ported. Full parity, actual large-field responsiveness, cross-platform
packaging, and scientific release acceptance remain open. The maintainer
must explicitly accept any deferred user-facing functionality before closing
M4.5. The 51 native CTests and previous exact native 10M reference demonstrate
their covered contracts, not all historical scientific model combinations.
