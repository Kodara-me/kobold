<#
.SYNOPSIS
Removes Kobold, installed with install-kobold.ps1.

.DESCRIPTION
Removes the installation folder, the Start menu shortcut and the entry in "Installed apps". The
settings (koboldrc), the cover cache and the Komga key in the Windows Credential Manager are left
alone, so that a later install finds them again. Use -WhatIf to see what would be removed.

.PARAMETER InstallDir
The installation folder (default: the folder of this script, or %LOCALAPPDATA%\Programs\Kobold).
#>
[CmdletBinding(SupportsShouldProcess)]
param(
    [string]$InstallDir
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$UninstallKey = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\Kobold'

if (-not $InstallDir) {
    $InstallDir = if (Test-Path (Join-Path $PSScriptRoot 'kobold-ardoise.exe')) { $PSScriptRoot } else { Join-Path $env:LOCALAPPDATA 'Programs\Kobold' }
}
$InstallDir = [System.IO.Path]::GetFullPath($InstallDir)

# Only a folder that holds Kobold is removed.
if ((Test-Path $InstallDir) -and -not (Test-Path (Join-Path $InstallDir 'kobold-ardoise.exe'))) {
    throw "$InstallDir does not hold Kobold: nothing removed."
}

Get-Process -Name 'kobold-ardoise' -ErrorAction SilentlyContinue | ForEach-Object {
    if ($PSCmdlet.ShouldProcess("process $($_.Id)", 'Stop Kobold')) { $_ | Stop-Process -Force }
}

$shortcut = Join-Path ([Environment]::GetFolderPath('Programs')) 'Kobold.lnk'
if ((Test-Path $shortcut) -and $PSCmdlet.ShouldProcess($shortcut, 'Remove')) { Remove-Item -Force $shortcut }
if ((Test-Path $UninstallKey) -and $PSCmdlet.ShouldProcess($UninstallKey, 'Remove')) { Remove-Item -Force -Recurse $UninstallKey }

if (Test-Path $InstallDir) {
    if ($PSCmdlet.ShouldProcess($InstallDir, 'Remove the installation folder')) {
        # This script may run from the folder it removes: leave it first.
        Set-Location $env:TEMP
        Remove-Item -Force -Recurse $InstallDir
    }
}

Write-Host 'Kobold is removed. Its settings and the Komga key were kept.'
