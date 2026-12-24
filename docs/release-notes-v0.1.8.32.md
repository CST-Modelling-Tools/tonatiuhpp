# Tonatiuh++ v0.1.8.32

## Highlights

- Correctly recognize Qt Installer Framework update responses, including XML accompanied by diagnostic messages, while retaining support for legacy responses and rejecting invalid ones.
- Improved Windows document registration for project (`.tnhpp`) and script (`.tnhpps`) files, application icons and Default Apps integration. Installer registration uses reversible operations, without directly changing Explorer's user-selected default.
- Linux desktop and MIME integration, and macOS document associations and native file-open handling. Scripts open in the script editor rather than executing automatically.
- Updated GitHub Actions dependencies for Node.js 24 and extended installer registration and cleanup tests.

## Updating from an existing installation

Earlier releases can incorrectly report an unrecognized update response even when the update is available. If this happens, close Tonatiuh++ and launch the installed MaintenanceTool directly in updater mode. For example, on Windows:

```powershell
Start-Process -FilePath "C:\tonatiuhpp\MaintenanceTool.exe" -ArgumentList "--start-updater" -WorkingDirectory "C:\tonatiuhpp"
```

Adjust the path to your actual installation. Confirm the installed version after the update. Windows respects existing user-selected default applications; if scripts still open with an old or incorrect application, use Windows Default Apps or Open with to select Tonatiuh++.

## Scientific integrity and graphics

No intentional changes to the scientific kernel, ray-tracing algorithms, random streams or scene formats. The fresh canonical 500-million-ray Windows Release run exactly reproduced the v0.1.8.31 binary flux grid; independent output integrity and historical numerical tolerance checks passed. All 229 local Windows Release CTests passed. The reduced-ray performance assessment was inconclusive because of timing instability; the maintainer accepted the residual uncertainty without claiming a proven ray-tracing speedup. Normal graphics retain Coin3D. A forced render-cache experiment was rejected and reverted after real-viewer measurements showed severe slowdowns with shadows. Production GPU hardware instancing is not included.

See the [release acceptance record](release-acceptance-v0.1.8.32.md) for validation results and limitations.
