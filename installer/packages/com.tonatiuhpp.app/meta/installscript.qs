function tonatiuhExecutablePath()
{
    var path = installer.value("TargetDir") + "/bin/tonatiuhpp-gui.exe";
    return path.replace(/\//g, "\\");
}

function quote(path)
{
    return "\"" + path + "\"";
}

function setWindowsRegistration(hive, keyPath, name, value, allUsers)
{
    // GlobalConfig stores the literal registry value and its prior value.
    // IFW restores it only if it still matches what this installation wrote.
    // "Default" denotes the unnamed value in the QSettings Windows backend.
    var registryPath = hive + "\\" + keyPath;
    if (allUsers)
        component.addElevatedOperation("GlobalConfig", registryPath, name, value);
    else
        component.addOperation("GlobalConfig", registryPath, name, value);
}

function registerWindowsFileType(hive, extension, description, contentType, progId,
                                 command, icon, allUsers)
{
    // IFW 4.7 RegisterFileType consumes ProgId= during installation and
    // serializes the remaining arguments; undo then targets an auto-file
    // ProgID instead of ours. Own each value with reversible GlobalConfig
    // operations rather than deleting complete keys or using that operation.
    var classes = "Software\\Classes\\";
    var ext = classes + extension;
    var prog = classes + progId;
    setWindowsRegistration(hive, ext, "Default", progId, allUsers);
    setWindowsRegistration(hive, ext, "Content Type", contentType, allUsers);
    setWindowsRegistration(hive, ext + "\\OpenWithProgIds", progId, "", allUsers);
    setWindowsRegistration(hive, prog, "Default", description, allUsers);
    setWindowsRegistration(hive, prog + "\\DefaultIcon", "Default", icon, allUsers);
    setWindowsRegistration(hive, prog + "\\shell\\Open\\Command", "Default", command, allUsers);
    setWindowsRegistration(hive, classes + "Applications\\" + progId + "\\shell\\Open\\Command",
                           "Default", command, allUsers);
}

function addWindowsAssociationRefresh()
{
    // RegisterFileType also notified Explorer of association changes. Keep
    // that behavior without relying on its defective undo. Notification is
    // best-effort (for example PowerShell may be constrained by local policy);
    // registry writes and their undo remain authoritative and checked.
    var powershell = installer.environmentVariable("SystemRoot").replace(/\//g, "\\")
        + "\\System32\\WindowsPowerShell\\v1.0\\powershell.exe";
    var command = "try { Add-Type -TypeDefinition 'public static class TonatiuhShellChange { "
        + "[System.Runtime.InteropServices.DllImport(\"shell32.dll\")] "
        + "public static extern void SHChangeNotify(int eventId, uint flags, "
        + "System.IntPtr item1, System.IntPtr item2); }' -ErrorAction Stop; "
        + "[TonatiuhShellChange]::SHChangeNotify(0x08000000, 0, [IntPtr]::Zero, [IntPtr]::Zero) "
        + "} catch { Write-Warning ('Tonatiuh++ association refresh: ' + $_.Exception.Message) }; exit 0";
    // Place one operation on each side of the registry operations. IFW runs
    // undo in reverse order, so Explorer is notified after either transaction.
    component.addOperation("Execute", powershell, "-NoProfile", "-NonInteractive", "-Command", command,
                           "UNDOEXECUTE", powershell, "-NoProfile", "-NonInteractive", "-Command", command);
}

function registerWindowsFileTypes()
{
    var executable = tonatiuhExecutablePath();
    var command = quote(executable) + " \"%1\"";
    var icon = quote(executable) + ",0";
    var allUsers = installer.value("AllUsers") === "true";
    var hive = allUsers ? "HKEY_LOCAL_MACHINE" : "HKEY_CURRENT_USER";

    // Keep established ProgIDs so existing valid user choices still work.
    addWindowsAssociationRefresh();
    registerWindowsFileType(hive, ".tnhpp", "Tonatiuh++ project file",
                            "application/x-tonatiuhpp-project",
                            "TonatiuhPP.Project", command, icon, allUsers);
    registerWindowsFileType(hive, ".tnhpps", "Tonatiuh++ script file",
                            "application/x-tonatiuhpp-script",
                            "TonatiuhPP.Script", command, icon, allUsers);

    // Advertise the application's capabilities in Windows Default Apps.
    // These are claims of support, not forced changes to user preferences.
    var capabilities = "Software\\TonatiuhPP\\Capabilities";
    setWindowsRegistration(hive, capabilities, "ApplicationName", "Tonatiuh++", allUsers);
    setWindowsRegistration(hive, capabilities, "ApplicationDescription",
                           "Solar optical ray tracing, project and script editor", allUsers);
    setWindowsRegistration(hive, capabilities, "ApplicationIcon", icon, allUsers);
    setWindowsRegistration(hive, capabilities + "\\FileAssociations",
                           ".tnhpp", "TonatiuhPP.Project", allUsers);
    setWindowsRegistration(hive, capabilities + "\\FileAssociations",
                           ".tnhpps", "TonatiuhPP.Script", allUsers);
    setWindowsRegistration(hive, "Software\\RegisteredApplications",
                           "Tonatiuh++", capabilities, allUsers);
    addWindowsAssociationRefresh();
}

function isWindowsInstaller()
{
    return typeof systemInfo !== "undefined" && systemInfo.productType === "windows";
}

function registerLinuxDesktop()
{
    // Do not write to system directories or force a user's default application.
    // IFW installs the helper before executing this operation, and undo runs
    // before payload removal. Capture dataRoot for upgrades/uninstallation.
    if (installer.value("AllUsers") === "true")
        return;
    var root = installer.value("TargetDir");
    var dataRoot = installer.environmentVariable("XDG_DATA_HOME");
    if (dataRoot.charAt(0) !== "/")
        dataRoot = installer.value("HomeDir") + "/.local/share";
    var script = root + "/share/tonatiuhpp/desktop/register-linux-desktop.sh";
    component.addOperation("Execute", "/bin/bash", script, "install", root, dataRoot,
                           "UNDOEXECUTE", "/bin/bash", script, "uninstall", root, dataRoot);
}

function Component()
{
}

Component.prototype.createOperations = function()
{
    component.createOperations();

    if (isWindowsInstaller())
        registerWindowsFileTypes();
    else if (typeof systemInfo !== "undefined" && systemInfo.kernelType === "linux")
        registerLinuxDesktop();
}
