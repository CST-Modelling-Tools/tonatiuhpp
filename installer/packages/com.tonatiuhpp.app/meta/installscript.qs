function tonatiuhExecutablePath()
{
    var path = installer.value("TargetDir") + "/bin/tonatiuhpp-gui.exe";
    return path.replace(/\//g, "\\");
}

function quote(path)
{
    return "\"" + path + "\"";
}

function registerWindowsFileType(extension, description, contentType, progId,
                                 command, icon, allUsers)
{
    if (allUsers)
        component.addElevatedOperation("RegisterFileType", extension, command,
                                       description, contentType, icon, "ProgId=" + progId);
    else
        component.addOperation("RegisterFileType", extension, command,
                               description, contentType, icon, "ProgId=" + progId);
}

function setWindowsRegistration(hive, keyPath, name, value, allUsers)
{
    // GlobalConfig is a reversible IFW operation. Use the same user/system
    // scope as RegisterFileType; never change Explorer's UserChoice.
    var registryPath = hive + "\\" + keyPath;
    if (allUsers)
        component.addElevatedOperation("GlobalConfig", registryPath, name, value);
    else
        component.addOperation("GlobalConfig", registryPath, name, value);
}

function registerWindowsFileTypes()
{
    var executable = tonatiuhExecutablePath();
    var command = quote(executable) + " \"%1\"";
    var icon = quote(executable) + ",0";
    var allUsers = installer.value("AllUsers") === "true";
    var hive = allUsers ? "HKEY_LOCAL_MACHINE" : "HKEY_CURRENT_USER";

    // Keep established ProgIDs so existing valid user choices still work.
    registerWindowsFileType("tnhpp", "Tonatiuh++ project file",
                            "application/x-tonatiuhpp-project",
                            "TonatiuhPP.Project", command, icon, allUsers);
    registerWindowsFileType("tnhpps", "Tonatiuh++ script file",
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
