# Desktop file integration

Tonatiuh++ projects (`.tnhpp`) and scripts (`.tnhpps`) open in the GUI. Scripts open in the script editor, without running automatically. Use the existing explicit scripting commands to execute them. File suffix matching is case-insensitive.

## Windows

Install with Qt IFW. The installer declares the two supported file types and Windows Default Apps capabilities, using its current-user or explicitly elevated all-users scope. Windows retains control of the selected default handler; select Tonatiuh++ in Default Apps if necessary. The installer uses IFW GlobalConfig for individual association, ProgID, Applications and capability values: undo restores the prior value only if the current value still matches the installation's write. This avoids IFW 4.7 RegisterFileType's loss of the custom ProgID on persisted undo. A best-effort Windows shell notification refreshes association caches after installation/removal; registry operations are authoritative. Previous-version upgrade/uninstall behavior, including legacy stale entries, must still be validated. The established ProgIDs are shared within the registry scope, so multiple versions do not have independently owned associations.

## Linux

The IFW component registers the application and both MIME types in the current user's XDG data directory, normally `~/.local/share`. The user may select Tonatiuh++ as the default in their desktop environment. The helper does not edit `mimeapps.list`. The package ships the original Tonatiuh logo converted to PNG, MIME XML and a registration helper. Desktop IDs are derived from installation paths so removing one installation retains another. Shared MIME icons are removed when the last corresponding registration is removed, provided their contents still match. Customized files are retained. The standard desktop/MIME cache utilities are invoked when available; missing utilities can delay discovery in minimal environments.

Automatic Linux registration is per-user only. To register an extracted archive, or to register an explicitly all-users installation for the current desktop user, run as that user, not with sudo:

```bash
root="/absolute/path/to/tonatiuhpp"
data_home="${XDG_DATA_HOME:-$HOME/.local/share}"
bash "$root/share/tonatiuhpp/desktop/register-linux-desktop.sh" install "$root" "$data_home"
```

Use the same helper with `uninstall` before removing an extracted archive. For IFW, undo performs this operation automatically.

## macOS

The installed `tonatiuhpp-gui.app` declares two exported UTIs (project and script), the corresponding extensions and MIME types, editor role and ICNS icon. Finder/Launch Services discover these declarations when the bundle is discovered or launched. If another application is already selected, use Finder's Open With or Get Info to select Tonatiuh++.

An initial native local file-open event can populate the first GUI window. Further desktop requests launch an independent GUI process with a positional document argument, consistent with Explorer/Linux desktop launches and avoiding unsafe replacement of a scene during ray tracing or scripting. Remote URLs are not accepted as desktop documents. Legacy explicit `-i` scripting and the separate CLI are unchanged.

## Native installer acceptance

The Windows hosted CI transaction generates and runs a real IFW installer with an isolated local repository, checks the current-user registry and icon resource with the installed association checker, verifies no change to UserChoice or the system registration, and runs MaintenanceTool purge. The acceptance artifact contains the installation, registry and cleanup evidence. This automation is restricted to disposable GitHub-hosted Windows runners. It does not simulate Explorer interaction, replace a previously selected alternative or validate previous-version upgrades and elevated installation.

Test in isolated desktop users or virtual machines. Install in a path containing spaces, verify the OS lists Tonatiuh++ as a supported handler, both file icons, both double-click paths, no automatic script execution, preservation of a previously selected alternative, and install/upgrade/uninstall. On Linux also test multiple installations and check MIME cache refresh; on macOS test both a fresh Finder launch and opening a second document while the application is running. Package metadata and tooling tests alone do not prove native installer or desktop acceptance.
