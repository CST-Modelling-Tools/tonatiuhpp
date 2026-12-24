# Read-only installed IFW package acceptance. Run in 64-bit PowerShell
# as the installation's normal interactive user, not as a different account.
param(
    [Parameter(Mandatory = $true)]
    [string]$InstallRoot,
    [ValidateSet("User", "System")]
    [string]$Scope = "User"
)

$ErrorActionPreference = "Stop"
if (-not [Environment]::Is64BitProcess) {
    throw "Run this check in 64-bit PowerShell."
}

$exe = Join-Path (Resolve-Path -LiteralPath $InstallRoot).Path "bin\tonatiuhpp-gui.exe"
if (-not (Test-Path -LiteralPath $exe -PathType Leaf)) {
    throw "Installed GUI executable not found: $exe"
}

$hive = if ($Scope -eq "System") {
    [Microsoft.Win32.Registry]::LocalMachine
} else {
    [Microsoft.Win32.Registry]::CurrentUser
}

function Read-RegistryValue($root, [string]$path, [string]$name) {
    $key = $root.OpenSubKey($path)
    if ($null -eq $key) { return $null }
    try { return $key.GetValue($name) } finally { $key.Dispose() }
}

function Assert-RegistryValue($root, [string]$path, [string]$name, [string]$expected) {
    $actual = Read-RegistryValue $root $path $name
    if ($null -eq $actual -or $actual -ne $expected) {
        throw "$path [$name]: expected '$expected', found '$actual'"
    }
    Write-Host "PASS: $path [$name]"
}

$capabilities = "Software\TonatiuhPP\Capabilities"
$icon = '"' + $exe + '",0'
$command = '"' + $exe + '" "%1"'
Assert-RegistryValue $hive "Software\RegisteredApplications" "Tonatiuh++" $capabilities
Assert-RegistryValue $hive $capabilities "ApplicationName" "Tonatiuh++"
Assert-RegistryValue $hive $capabilities "ApplicationDescription" "Solar optical ray tracing, project and script editor"
Assert-RegistryValue $hive $capabilities "ApplicationIcon" $icon

foreach ($entry in @(
    @{ Extension = ".tnhpp"; ProgId = "TonatiuhPP.Project"; Description = "Tonatiuh++ project file"; Mime = "application/x-tonatiuhpp-project" },
    @{ Extension = ".tnhpps"; ProgId = "TonatiuhPP.Script"; Description = "Tonatiuh++ script file"; Mime = "application/x-tonatiuhpp-script" }
)) {
    $ext = $entry.Extension
    $prog = $entry.ProgId
    Assert-RegistryValue $hive "$capabilities\FileAssociations" $ext $prog
    Assert-RegistryValue $hive "Software\Classes\$ext" "" $prog
    Assert-RegistryValue $hive "Software\Classes\$ext" "Content Type" $entry.Mime
    Assert-RegistryValue $hive "Software\Classes\$ext\OpenWithProgIds" $prog ""
    Assert-RegistryValue $hive "Software\Classes\$prog\DefaultIcon" "" $icon
    Assert-RegistryValue $hive "Software\Classes\$prog\shell\Open\Command" "" $command
    Assert-RegistryValue $hive "Software\Classes\Applications\$prog\shell\Open\Command" "" $command
    Assert-RegistryValue $hive "Software\Classes\$prog" "" $entry.Description
    Assert-RegistryValue ([Microsoft.Win32.Registry]::ClassesRoot) "$prog\shell\Open\Command" "" $command

    $choice = Read-RegistryValue ([Microsoft.Win32.Registry]::CurrentUser) `
        "Software\Microsoft\Windows\CurrentVersion\Explorer\FileExts\$ext\UserChoice" "ProgId"
    if ($choice) {
        Write-Host "INFO: $ext explicit Explorer choice: $choice"
    } else {
        Write-Host "INFO: $ext has no explicit Explorer choice"
    }
}

if (-not ("TonatiuhInstalledIconCheck" -as [type])) {
    Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class TonatiuhInstalledIconCheck {
    [DllImport("shell32.dll", CharSet = CharSet.Unicode)]
    public static extern uint ExtractIconEx(string file, int index,
        IntPtr largeIcons, IntPtr smallIcons, uint count);
}
'@
}
$iconGroups = [TonatiuhInstalledIconCheck]::ExtractIconEx(
    $exe, -1, [IntPtr]::Zero, [IntPtr]::Zero, 0)
if ($iconGroups -eq 0 -or $iconGroups -eq [uint32]::MaxValue) {
    throw "No readable embedded icon group found in $exe"
}
Write-Host "PASS: embedded icon groups: $iconGroups"
Write-Host "PASS: installed Windows registration and icon resource checks"
Write-Host "Manual Explorer, Default Apps, upgrade and uninstall checks remain required."
