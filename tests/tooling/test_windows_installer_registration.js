// Network-free check of the actual IFW component script's planned operations.
// This is not a replacement for an actual IFW install/uninstall transaction.
"use strict";
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const vm = require("node:vm");

const script = fs.readFileSync(path.resolve(__dirname,
    "../../installer/packages/com.tonatiuhpp.app/meta/installscript.qs"), "utf8");

function runCase(productType, allUsers, targetDir, xdgDataHome = "") {
    const calls = [];
    const context = vm.createContext({
        systemInfo: { productType, kernelType: productType === "windows" ? "winnt" :
            productType === "macos" ? "darwin" : "linux" },
        installer: {
            value: key => ({ TargetDir: targetDir, AllUsers: allUsers, HomeDir: "/home/test" })[key],
            environmentVariable: key => key === "XDG_DATA_HOME" ? xdgDataHome : ""
        },
        component: {
            createOperations: () => calls.push(["default"]),
            addOperation: (...args) => calls.push(["normal", ...args]),
            addElevatedOperation: (...args) => calls.push(["elevated", ...args])
        }
    });
    vm.runInContext(script + "\nnew Component().createOperations();", context);

    const expected = [["default"]];
    if (productType === "windows") {
        const scope = allUsers === "true" ? "elevated" : "normal";
        const hive = allUsers === "true" ? "HKEY_LOCAL_MACHINE" : "HKEY_CURRENT_USER";
        const executable = targetDir.replaceAll("/", "\\") + "\\bin\\tonatiuhpp-gui.exe";
        const command = '"' + executable + '" "%1"';
        const icon = '"' + executable + '",0';
        const capabilities = "Software\\TonatiuhPP\\Capabilities";
        expected.push(
            [scope, "RegisterFileType", "tnhpp", command, "Tonatiuh++ project file",
                "application/x-tonatiuhpp-project", icon, "ProgId=TonatiuhPP.Project"],
            [scope, "RegisterFileType", "tnhpps", command, "Tonatiuh++ script file",
                "application/x-tonatiuhpp-script", icon, "ProgId=TonatiuhPP.Script"],
            [scope, "GlobalConfig", hive + "\\" + capabilities, "ApplicationName", "Tonatiuh++"],
            [scope, "GlobalConfig", hive + "\\" + capabilities, "ApplicationDescription",
                "Solar optical ray tracing, project and script editor"],
            [scope, "GlobalConfig", hive + "\\" + capabilities, "ApplicationIcon", icon],
            [scope, "GlobalConfig", hive + "\\" + capabilities + "\\FileAssociations",
                ".tnhpp", "TonatiuhPP.Project"],
            [scope, "GlobalConfig", hive + "\\" + capabilities + "\\FileAssociations",
                ".tnhpps", "TonatiuhPP.Script"],
            [scope, "GlobalConfig", hive + "\\Software\\RegisteredApplications",
                "Tonatiuh++", capabilities]
        );
    } else if (productType !== "macos" && allUsers !== "true") {
        const data = xdgDataHome.startsWith("/") ? xdgDataHome : "/home/test/.local/share";
        const helper = targetDir + "/share/tonatiuhpp/desktop/register-linux-desktop.sh";
        expected.push(["normal", "Execute", "/bin/bash", helper, "install", targetDir, data,
            "UNDOEXECUTE", "/bin/bash", helper, "uninstall", targetDir, data]);
    }
    assert.deepEqual(calls, expected);
    console.log("PASS: " + productType + ", AllUsers=" + allUsers + ", " + targetDir);
}

runCase("windows", "false", "C:/Applications/TonatiuhPP");
runCase("windows", "false", "C:/Users/Test User/Tonatiuh++");
runCase("windows", "true", "C:/Program Files/Tonatiuh++");
runCase("macos", "false", "/Applications/TonatiuhPP");
runCase("ubuntu", "false", "/home/test/TonatiuhPP");

runCase("fedora", "false", "/home/test/Tonatiuh++ Install", "/home/test/User Data");
runCase("ubuntu", "false", "/home/test/TonatiuhPP", "relative/path");
runCase("ubuntu", "true", "/opt/tonatiuhpp");
