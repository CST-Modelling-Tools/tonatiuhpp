# Tonatiuh++ v0.2.0.0

A major architectural release for concentrated solar thermal optical simulation. The Qt desktop application and command-line interface now share an independent scientific model and ray-tracing implementation; Google Filament replaces Coin3D and SoQt for interactive 3D visualization.

## Highlights

- **Native scientific architecture:** a single authoritative Qt/Eigen document, geometry, material, tracker, scene preparation and parallel ray-tracing implementation shared by the GUI, CLI and scripting environment. Scientific optical interactions do not depend on visual GPU meshes, materials, shadows or atmosphere.
- **Filament visualization:** responsive instanced rendering of large heliostat fields, reflective materials, directional shadows, geographic compass, illustrative daylight sky and atmosphere, perspective/orthographic cameras, selection and ray/photon overlays. The actual approximately 70,000-heliostat Christmas model passed Windows visual validation.
- **Desktop workflows:** familiar World/Resources/Scene panels, node and surface editing with effective parameter values, multi-selection, undo/redo, automatic tracking when a project or solar position changes, restored menus and icons, and a modeless script editor. Ordinary ray tracing, cumulative flux analysis and integrated surface-power analysis use the shared scientific engine.
- **Scripting and projects:** native interpretation and editing of supported existing `.tnhpp` projects and `.tnhpps` scripts, shared command-line scientific analysis and photon file export. Unsupported or ambiguous input is rejected rather than silently substituted.
- **Simpler source builds:** Qt, Eigen and, for the graphical application, Filament. The old Coin3D/SoQt/simage dependency bootstrap is removed. See the [source build instructions](https://github.com/CST-Modelling-Tools/tonatiuhpp/blob/v0.2.0.0/docs/developer-setup.md).

## Platforms

| Operating system | Official package architecture |
|---|---|
| Windows | x64 |
| Ubuntu 26.04 LTS | x64 |
| macOS 26 | arm64 (Apple Silicon) |

The release uses Qt 6.10.1 and Filament v1.82.0. The official Linux SDK requires the newer Linux runtime baseline; older Ubuntu versions and other architectures are not guaranteed compatible. X11/XWayland is the default Linux window-system route; pure Wayland is not yet validated. The three-platform native build/test and package rehearsal succeeded. Physical Linux/macOS GUI interaction has not been independently validated to the same extent as Windows.

## Scientific validation and performance

A fresh 500-million-ray canonical heliostat-field computation (16 workers, fixed seed) was independently compared with the officially published v0.1.8.32 and the intact historical reference. The candidate receiver power was 42.206996 MW, differing from the preceding release by +0.0000841%; peak flux differed by +0.010056%. Relative L1 spatial flux-grid difference was 0.029820%, RMS difference 0.001136 MW/m². Both historical and prior-release numerical tolerance checks passed; the cross-version grid is not bitwise identical and the reviewed differences were explicitly accepted. Within-version scientific repeatability was exact.

The native version also successfully traced the tested Fresnel concentrator at 30° solar elevation, a configuration that the published v0.1.8.32 rejected because of invalid conservative world-space bounds.

Controlled reduced-ray timing showed an observed 17.283% paired reduction in elapsed time; all three ABBA blocks favored the candidate. Timing stability criteria were not satisfied, so the maintainer accepted the inconclusive measurement with **no certified speedup**. Detailed evidence, including explicit performance uncertainty, is available in the [release acceptance record](https://github.com/CST-Modelling-Tools/tonatiuhpp/blob/v0.2.0.0/docs/release-acceptance-v0.2.0.0.md).

## Compatibility and upgrading

- Keep backup copies of important projects and scripts before migrating. Existing supported ASCII project files retain their extension and physical semantics; projects using unsupported external terrain/tracker display meshes, general shared definitions or historical array forms may require adaptation.
- Arbitrary Coin-based binary plugins are not supported. Supported scientific models now live in the native library.
- Some specialized desktop features (3D transformation gizmos, multi-view, viewport capture, external assets and advanced photon-link/export workflows) still differ from the previous release. See the [GUI functionality comparison](https://github.com/CST-Modelling-Tools/tonatiuhpp/blob/v0.2.0.0/docs/gui-functionality-parity.md) for scope.
- For existing installations, use MaintenanceTool or the appropriate official installer. The versioned installer/repository rehearsal succeeded; a live v0.1.8.32-to-v0.2.0.0 MaintenanceTool upgrade was not independently exercised. Preserve important data and settings before upgrading; an isolated installation is preferable for evaluating compatibility. If a new update is not recognized in an older installation, close Tonatiuh++ and launch its existing MaintenanceTool directly in updater mode.
