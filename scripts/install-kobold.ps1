<#
.SYNOPSIS
Installs or updates Kobold on Windows, with what it needs to run.

.DESCRIPTION
Installs the Kobold application (kobold-ardoise.exe, and the kobold.exe command line when it was built)
from a build directory into the current user's programs folder, with the Qt libraries it needs
(windeployqt) and its other libraries. No administrator rights are needed.

Then installs what Kobold needs to work:
  - kepubify, which converts EPUB books for the Kobo: downloaded from its official release
    (https://github.com/pgaskin/kepubify/releases) next to kobold-ardoise.exe, where Kobold finds it.
  - 7-Zip, which reads CBR comics: installed with winget.
  - kcc-c2e, the command line of Kindle Comic Converter, which converts comics: downloaded from the
    latest official release (https://github.com/ciromattia/kcc/releases) next to kobold-ardoise.exe.
Each one is skipped when it is already installed and recent enough.

It also adds a Start menu shortcut and an entry in "Installed apps". Run uninstall-kobold.ps1 (copied
into the installation folder) to remove it; the settings and the Komga key are left alone.

Every path option may be relative: it is resolved against the current PowerShell location.
Use -WhatIf to see what would be done without changing anything.

.PARAMETER BuildDir
Build directory of Kobold, configured with -DBUILD_ARDOISE_GUI=ON (default: build-ardoise next to this
script's folder).
.PARAMETER QtDir
Qt installation holding bin\windeployqt.exe (default: read from <BuildDir>\CMakeCache.txt).
.PARAMETER InstallDir
Where Kobold is installed (default: %LOCALAPPDATA%\Programs\Kobold).
.PARAMETER NoPrerequisites
Install only Kobold: no kepubify, 7-Zip or kcc-c2e.
.PARAMETER StageOnly
Deploy Kobold and its libraries into InstallDir and stop: no prerequisites, no Start menu shortcut, no
entry in "Installed apps". Used to prepare the files of the Windows installer.
.PARAMETER NoComics
Do not install the comic tools (7-Zip and kcc-c2e); kepubify is still installed.

.EXAMPLE
.\install-kobold.ps1
.EXAMPLE
.\install-kobold.ps1 -NoComics
.EXAMPLE
.\install-kobold.ps1 -WhatIf
#>
[CmdletBinding(SupportsShouldProcess)]
param(
    [string]$BuildDir,
    [string]$QtDir,
    [string]$InstallDir,
    [switch]$NoPrerequisites,
    [switch]$NoComics,
    [switch]$StageOnly
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$ApplicationName = 'kobold-ardoise.exe'
$UninstallKey = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\Kobold'

function Resolve-InCurrentLocation([string]$Path) {
    if ([System.IO.Path]::IsPathRooted($Path)) { return [System.IO.Path]::GetFullPath($Path) }
    return [System.IO.Path]::GetFullPath((Join-Path (Get-Location).ProviderPath $Path))
}

function Read-CacheValue([string]$CacheFile, [string]$Name) {
    $line = Select-String -Path $CacheFile -Pattern "^$([regex]::Escape($Name)):[A-Z]+=(.*)$" | Select-Object -First 1
    if ($line) { return $line.Matches[0].Groups[1].Value }
    return $null
}

# Renames a library in the import table of an executable: the same name in the file, a shorter or
# equal one, so that nothing moves.
function Rename-Import([string]$Executable, [string]$OldName, [string]$NewName) {
    if ($NewName.Length -gt $OldName.Length) { throw "$NewName is longer than $OldName." }
    $latin1 = [System.Text.Encoding]::GetEncoding(28591)
    $text = $latin1.GetString([System.IO.File]::ReadAllBytes($Executable))
    # The name is a NUL-terminated string; the new one is padded with NULs to the old length.
    $old = $OldName + [char]0
    $new = $NewName + ([string][char]0 * ($OldName.Length - $NewName.Length + 1))
    $count = 0
    for ($i = $text.IndexOf($old, [StringComparison]::OrdinalIgnoreCase); $i -ge 0; $i = $text.IndexOf($old, $i + $old.Length, [StringComparison]::OrdinalIgnoreCase)) { $count++ }
    if ($count -eq 0) { throw "$Executable does not import $OldName." }
    [System.IO.File]::WriteAllBytes($Executable, $latin1.GetBytes($text.Replace($old, $new, [StringComparison]::OrdinalIgnoreCase)))
}

# --- Locations -----------------------------------------------------------------------------------
if (-not $BuildDir) { $BuildDir = Join-Path (Split-Path -Parent $PSScriptRoot) 'build-ardoise' }
$BuildDir = Resolve-InCurrentLocation $BuildDir
if (-not $InstallDir) { $InstallDir = Join-Path $env:LOCALAPPDATA 'Programs\Kobold' }
$InstallDir = Resolve-InCurrentLocation $InstallDir

$cache = Join-Path $BuildDir 'CMakeCache.txt'
if (-not (Test-Path $cache)) { throw "No CMake build found in $BuildDir (CMakeCache.txt is missing). Build Kobold with -DBUILD_ARDOISE_GUI=ON first." }
$application = Join-Path $BuildDir "src\app\widgets\$ApplicationName"
if (-not (Test-Path $application)) { throw "$ApplicationName is not built in $BuildDir. Build the kobold-ardoise target first." }

if (-not $QtDir) {
    $qt6Dir = Read-CacheValue $cache 'Qt6_DIR'
    if ($qt6Dir) { $QtDir = [System.IO.Path]::GetFullPath((Join-Path $qt6Dir '..\..\..')) }
}
if (-not $QtDir) { throw 'The Qt installation is unknown: pass -QtDir.' }
$QtDir = Resolve-InCurrentLocation $QtDir
$windeployqt = Join-Path $QtDir 'bin\windeployqt.exe'
if (-not (Test-Path $windeployqt)) { throw "windeployqt.exe not found in $QtDir\bin." }

# --- Kobold --------------------------------------------------------------------------------------
Write-Host "Installing Kobold into $InstallDir"
if ($PSCmdlet.ShouldProcess($InstallDir, 'Create the installation folder')) {
    New-Item -ItemType Directory -Force -Path $InstallDir | Out-Null
}

$files = @($application)
$cli = Join-Path $BuildDir 'src\cli\kobold.exe'
if (Test-Path $cli) { $files += $cli }
# The libraries linked at build time (vcpkg's, copied next to the executable).
foreach ($library in Get-ChildItem -Path (Split-Path -Parent $application) -Filter '*.dll') { $files += $library.FullName }
# QtKeychain, which stores the Komga key in the Windows Credential Manager. windeployqt takes any
# library named qt* for a Qt module and looks for it in Qt's own folder, where QtKeychain is not:
# the installed copy of the executables imports it under another name.
$keychainDll = $null
$keychainInstalledName = $null
$keychainDir = Read-CacheValue $cache 'Qt6Keychain_DIR'
if ($keychainDir) {
    $keychainBin = Join-Path (Resolve-InCurrentLocation (Join-Path $keychainDir '..\..\..')) 'bin'
    $keychainDll = Get-ChildItem -Path $keychainBin -Filter '*qt6keychain.dll' -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($keychainDll) {
        $keychainInstalledName = if ($keychainDll.Name -like 'qt*') { 'keychain6.dll' } else { $keychainDll.Name }
    } else {
        Write-Warning "The QtKeychain library was not found in ${keychainBin}: the Komga key cannot be stored."
    }
}
foreach ($file in $files) {
    if ($PSCmdlet.ShouldProcess($file, "Copy to $InstallDir")) { Copy-Item -Force -Path $file -Destination $InstallDir }
}
if ($keychainDll -and $PSCmdlet.ShouldProcess($keychainDll.FullName, "Copy to $InstallDir\$keychainInstalledName")) {
    Copy-Item -Force -Path $keychainDll.FullName -Destination (Join-Path $InstallDir $keychainInstalledName)
    if ($keychainInstalledName -ne $keychainDll.Name) {
        foreach ($program in @($ApplicationName, 'kobold.exe')) {
            $installed = Join-Path $InstallDir $program
            if (Test-Path $installed) { Rename-Import $installed $keychainDll.Name $keychainInstalledName }
        }
    }
}

if ($PSCmdlet.ShouldProcess("$InstallDir\$ApplicationName", 'Deploy the Qt libraries (windeployqt)')) {
    & $windeployqt --release --no-translations --no-system-d3d-compiler --no-opengl-sw --no-compiler-runtime (Join-Path $InstallDir $ApplicationName)
    if ($LASTEXITCODE -ne 0) { throw "windeployqt failed (exit code $LASTEXITCODE)." }
}

# --- Prerequisites -------------------------------------------------------------------------------
if (-not $NoPrerequisites -and -not $StageOnly) {
    & (Join-Path $PSScriptRoot 'install-prerequisites.ps1') -InstallDir $InstallDir -NoComics:$NoComics -WhatIf:$WhatIfPreference
}

# --- Start menu and Installed apps ---------------------------------------------------------------
if ($StageOnly) {
    Write-Host "Kobold is staged in $InstallDir"
    return
}
$uninstaller = Join-Path $InstallDir 'uninstall-kobold.ps1'
if ($PSCmdlet.ShouldProcess($InstallDir, 'Add the Start menu shortcut and the uninstaller')) {
    Copy-Item -Force -Path (Join-Path $PSScriptRoot 'uninstall-kobold.ps1') -Destination $uninstaller

    $shortcutPath = Join-Path ([Environment]::GetFolderPath('Programs')) 'Kobold.lnk'
    $shell = New-Object -ComObject WScript.Shell
    $shortcut = $shell.CreateShortcut($shortcutPath)
    $shortcut.TargetPath = Join-Path $InstallDir $ApplicationName
    $shortcut.WorkingDirectory = $InstallDir
    $shortcut.Description = 'Kobold: Komga to Kobo'
    $shortcut.Save()

    New-Item -Force -Path $UninstallKey | Out-Null
    Set-ItemProperty -Path $UninstallKey -Name DisplayName -Value 'Kobold'
    Set-ItemProperty -Path $UninstallKey -Name Publisher -Value 'Kodara'
    Set-ItemProperty -Path $UninstallKey -Name InstallLocation -Value $InstallDir
    Set-ItemProperty -Path $UninstallKey -Name DisplayIcon -Value (Join-Path $InstallDir $ApplicationName)
    Set-ItemProperty -Path $UninstallKey -Name UninstallString -Value "powershell.exe -NoProfile -ExecutionPolicy Bypass -File `"$uninstaller`""
    Set-ItemProperty -Path $UninstallKey -Name NoModify -Value 1 -Type DWord
    Set-ItemProperty -Path $UninstallKey -Name NoRepair -Value 1 -Type DWord
}

Write-Host 'Kobold is installed. Start it from the Start menu.'
