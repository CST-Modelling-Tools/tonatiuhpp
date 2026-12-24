# Tonatiuh++ v0.1.8.31 — release notes

## Highlights

- Much faster construction of large heliostat fields. In the Windows development fixture with 70,000 planar mirrors, script construction fell from approximately eight minutes to about 20–22 seconds; 100,000 mirrors completed in about 36 seconds. Actual results vary with models, hardware and software configuration.
- Correct camera position and heading, sky alignment and independent sky clipping. North corresponds to the +Y direction. Perspective and orthographic projections now have independent, meaningful parameters.
- The Windows GUI launches without a separate persistent console window. The separate CLI remains available for terminal automation.
- Improved scene-tree query performance, Coin sensor processing, and coalesced SoQt notifications/timer scheduling. Scene identity, selection, editing and undo/redo behavior are retained.
- Reproducible third-party revision/patch management and centralized Python build requirements.

## Camera compatibility

World/Camera angle is the perspective field of view in degrees (default 30). Disabling perspective selects a true orthographic camera with the independent orthographicHeight parameter in metres (default 1000). Legacy saved views relying on the former behavior may need adjustment. Invalid lens values fall back to defaults. Existing scientific scene geometry and scripting workflows are retained; camera behavior intentionally changes to correct the projection defects.

## Scientific integrity

The canonical 500-million-ray Release simulation reproduced the accepted v0.1.8.30 flux-grid SHA-256 exactly. All 227 Windows Release regression tests passed, including 187 scientific-labeled tests and six native GUI tests. The immutable historical benchmark is unchanged. The controlled reduced-ray performance assessment was inconclusive owing to stability limits; the maintainer explicitly accepted the limitation without claiming a ray-tracing speedup.

## Experimental work

GPU hardware instancing was promising in an opt-in matched synthetic OpenGL benchmark, but is NOT a production rendering feature of this release. Normal builds retain Coin3D and exclude graphics/construction/phase timing instrumentation. Production instancing, shadows and capability-based fallback are planned for a subsequent cycle subject to validation.

## Known updater issue

Some earlier installations (confirmed for v0.1.8.29 and v0.1.8.30) report "Update check returned an unrecognized response" even when MaintenanceTool successfully discovers v0.1.8.31. Close Tonatiuh++ and launch the MaintenanceTool located in its installation directory directly in updater mode. For example, on Windows with the default installation shown below:

```powershell
Start-Process -FilePath "C:\tonatiuhpp\MaintenanceTool.exe" -ArgumentList "--start-updater" -WorkingDirectory "C:\tonatiuhpp"
```

Confirm the installation version after completing the normal updater wizard. The response-parser fix is planned for v0.1.8.32; existing v0.1.8.31 binaries are not modified.

See the [acceptance record](release-acceptance-v0.1.8.31.md). Cross-platform CI and production publication succeeded; independent downloaded package and installed-upgrade verification remain outstanding.
