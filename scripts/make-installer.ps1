<#
.SYNOPSIS
Builds the Windows installer of Kobold (Kobold-Setup-<version>.exe).

.DESCRIPTION
Stages Kobold, its libraries and Qt with install-kobold.ps1 -StageOnly into <OutputDir>\stage, then
compiles packaging\windows\kobold.iss with Inno Setup 6. The installer is written in <OutputDir>
(default: build-installer next to this script's folder).

Inno Setup is the only tool it needs besides the build of Kobold. When it is missing, the files are
staged anyway and the script says how to install it:
  winget install --id JRSoftware.InnoSetup --exact

.PARAMETER BuildDir
Build directory of Kobold, configured with -DBUILD_ARDOISE_GUI=ON (default: build-ardoise).
.PARAMETER QtDir
Qt installation holding bin\windeployqt.exe (default: read from the build directory).
.PARAMETER OutputDir
Where the staged files and the installer go (default: build-installer).
.PARAMETER Version
Version shown by the installer (default: the project version of the build).

.EXAMPLE
.\make-installer.ps1
#>
[CmdletBinding()]
param(
    [string]$BuildDir,
    [string]$QtDir,
    [string]$OutputDir,
    [string]$Version
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent $PSScriptRoot
function Resolve-InCurrentLocation([string]$Path) {
    if ([System.IO.Path]::IsPathRooted($Path)) { return [System.IO.Path]::GetFullPath($Path) }
    return [System.IO.Path]::GetFullPath((Join-Path (Get-Location).ProviderPath $Path))
}
if (-not $BuildDir) { $BuildDir = Join-Path $root 'build-ardoise' }
$BuildDir = Resolve-InCurrentLocation $BuildDir
if (-not $OutputDir) { $OutputDir = Join-Path $root 'build-installer' }
$OutputDir = Resolve-InCurrentLocation $OutputDir
$stage = Join-Path $OutputDir 'stage'

# The version of the project, from the build.
if (-not $Version) {
    $line = Select-String -Path (Join-Path $BuildDir 'CMakeCache.txt') -Pattern '^CMAKE_PROJECT_VERSION:[A-Z]+=(.*)$' -ErrorAction SilentlyContinue | Select-Object -First 1
    $Version = if ($line) { $line.Matches[0].Groups[1].Value } else { '0.0.0' }
}

# --- Stage ---------------------------------------------------------------------------------------
Write-Host "Staging Kobold $Version in $stage"
if (Test-Path $stage) { Remove-Item -Recurse -Force -LiteralPath $stage }
New-Item -ItemType Directory -Force -Path $OutputDir | Out-Null
$arguments = @{ BuildDir = $BuildDir; InstallDir = $stage; StageOnly = $true }
if ($QtDir) { $arguments.QtDir = $QtDir }
& (Join-Path $PSScriptRoot 'install-kobold.ps1') @arguments

# --- Compile -------------------------------------------------------------------------------------
$candidates = @(
    (Get-Command iscc -ErrorAction SilentlyContinue | ForEach-Object Source),
    (Join-Path ${env:ProgramFiles(x86)} 'Inno Setup 6\ISCC.exe'),
    (Join-Path $env:ProgramFiles 'Inno Setup 6\ISCC.exe'),
    (Join-Path $env:LOCALAPPDATA 'Programs\Inno Setup 6\ISCC.exe')
) | Where-Object { $_ -and (Test-Path $_) }
$iscc = $candidates | Select-Object -First 1
if (-not $iscc) {
    Write-Warning 'Inno Setup 6 is not installed: the files are staged, the installer is not built.'
    Write-Host 'Install it with:  winget install --id JRSoftware.InnoSetup --exact'
    Write-Host 'then run this script again.'
    exit 1
}

& $iscc "/DAppVersion=$Version" "/DStageDir=$stage" (Join-Path $root 'packaging\windows\kobold.iss')
if ($LASTEXITCODE -ne 0) { throw "Inno Setup failed (exit code $LASTEXITCODE)." }
Write-Host "Installer: $(Join-Path $OutputDir "Kobold-Setup-$Version.exe")"
