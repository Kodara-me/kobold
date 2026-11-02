<#
.SYNOPSIS
Installs what Kobold needs to convert books on Windows.

.DESCRIPTION
Installs, next to Kobold, the tools it calls (no administrator rights are needed, except what winget asks):
  - kepubify, which converts EPUB books for the Kobo: downloaded from its official release
    (https://github.com/pgaskin/kepubify/releases) into the installation folder, where Kobold finds it.
  - 7-Zip, which reads CBR comics: installed with winget.
  - kcc-c2e, the command line of Kindle Comic Converter, which converts comics: downloaded from the
    latest official release (https://github.com/ciromattia/kcc/releases) into the installation folder.
Each one is skipped when it is already installed and recent enough. Run by install-kobold.ps1 and by the
Windows installer; it can also be run alone, again, to repair a missing tool.

.PARAMETER InstallDir
The folder of Kobold (default: %LOCALAPPDATA%\Programs\Kobold).
.PARAMETER NoComics
Do not install the comic tools (7-Zip and kcc-c2e); kepubify is still installed.

.EXAMPLE
.\install-prerequisites.ps1 -InstallDir "$env:LOCALAPPDATA\Programs\Kobold"
#>
[CmdletBinding(SupportsShouldProcess)]
param(
    [string]$InstallDir,
    [switch]$NoComics
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$KepubifyUrl = 'https://github.com/pgaskin/kepubify/releases/latest/download/kepubify-windows-64bit.exe'
$KepubifyMinimum = [version]'4.0'
$KccReleaseApi = 'https://api.github.com/repos/ciromattia/kcc/releases/latest'
$KccMinimum = [version]'10.0'

if (-not $InstallDir) { $InstallDir = Join-Path $env:LOCALAPPDATA 'Programs\Kobold' }
$InstallDir = [System.IO.Path]::GetFullPath($InstallDir)

# Runs a program and returns what it printed (standard output and error); it is stopped after the delay.
# Sets $script:ToolProblem when it could not run, to say why.
function Invoke-Tool([string]$Executable, [string]$Argument, [int]$TimeoutSeconds = 120) {
    $script:ToolProblem = $null
    $info = New-Object System.Diagnostics.ProcessStartInfo
    $info.FileName = $Executable
    $info.Arguments = $Argument
    $info.UseShellExecute = $false
    $info.RedirectStandardOutput = $true
    $info.RedirectStandardError = $true
    $info.CreateNoWindow = $true
    try {
        $process = [System.Diagnostics.Process]::Start($info)
    } catch {
        $script:ToolProblem = "it cannot be started: $($_.Exception.Message)"
        return $null
    }
    $output = $process.StandardOutput.ReadToEndAsync()
    $errors = $process.StandardError.ReadToEndAsync()
    if (-not $process.WaitForExit($TimeoutSeconds * 1000)) {
        try { $process.Kill() } catch { }
        $script:ToolProblem = "it did not answer within $TimeoutSeconds seconds"
        return $null
    }
    $text = ($output.Result + [Environment]::NewLine + $errors.Result).Trim()
    if (-not $text) { $script:ToolProblem = "it printed nothing (exit code $($process.ExitCode))" }
    return $text
}

function Get-KepubifyVersion([string]$Executable) {
    $output = Invoke-Tool $Executable '--version'
    if ($output -match 'v?(\d+\.\d+(\.\d+)?)') { return [version]$Matches[1] }
    if ($output) { $script:ToolProblem = "unexpected answer: $($output.Split([char]10)[0].Trim())" }
    return $null
}

function Get-KccVersion([string]$Executable) {
    $output = Invoke-Tool $Executable '--help' 180
    if ($output -match 'comic2ebook v(\d+(\.\d+)+)') { return [version]$Matches[1] }
    if ($output) { $script:ToolProblem = 'the version banner "comic2ebook v..." is missing from its answer' }
    return $null
}

function Test-SevenZip {
    if (Get-Command 7z -ErrorAction SilentlyContinue) { return $true }
    foreach ($base in @($env:ProgramFiles, ${env:ProgramFiles(x86)}, $env:ProgramW6432)) {
        if ($base -and (Test-Path (Join-Path $base '7-Zip\7z.exe'))) { return $true }
    }
    return $false
}

function Install-Winget([string]$Id, [string]$Label) {
    if (-not (Get-Command winget -ErrorAction SilentlyContinue)) {
        Write-Warning "winget is not available: install $Label yourself (winget id $Id)."
        return
    }
    if ($PSCmdlet.ShouldProcess($Label, "winget install $Id")) {
        winget install --id $Id --exact --silent --accept-package-agreements --accept-source-agreements
        if ($LASTEXITCODE -ne 0 -and $LASTEXITCODE -ne -1978335189) {
            # -1978335189: already installed, nothing to upgrade.
            Write-Warning "winget could not install $Label (exit code $LASTEXITCODE)."
        }
    }
}

if ($PSCmdlet.ShouldProcess($InstallDir, 'Create the folder of the tools')) {
    New-Item -ItemType Directory -Force -Path $InstallDir | Out-Null
}

# --- kepubify ------------------------------------------------------------------------------------
$kepubify = Join-Path $InstallDir 'kepubify.exe'
$found = Get-Command kepubify -ErrorAction SilentlyContinue
$version = if (Test-Path $kepubify) { Get-KepubifyVersion $kepubify } elseif ($found) { Get-KepubifyVersion $found.Source } else { $null }
if ($version -and $version -ge $KepubifyMinimum) {
    Write-Host "kepubify $version is already installed."
} elseif ($PSCmdlet.ShouldProcess($KepubifyUrl, "Download kepubify to $kepubify")) {
    Write-Host 'Downloading kepubify...'
    # Windows only runs a file whose name ends in .exe, and the check below runs it.
    $temporary = [System.IO.Path]::ChangeExtension($kepubify, 'download.exe')
    try {
        Invoke-WebRequest -Uri $KepubifyUrl -OutFile $temporary -UseBasicParsing
        $downloaded = Get-KepubifyVersion $temporary
        if (-not $downloaded -or $downloaded -lt $KepubifyMinimum) {
            throw "The downloaded kepubify cannot be used: " + $(if ($downloaded) { "$downloaded is older than $KepubifyMinimum." } else { $script:ToolProblem })
        }
        Move-Item -Force -Path $temporary -Destination $kepubify
        Write-Host "kepubify $downloaded installed."
    } finally {
        Remove-Item -Force -ErrorAction SilentlyContinue $temporary
    }
}

# --- the comic tools -----------------------------------------------------------------------------
if (-not $NoComics) {
    if (Test-SevenZip) {
        Write-Host '7-Zip is already installed.'
    } else {
        Install-Winget '7zip.7zip' '7-Zip'
    }

    $kcc = Join-Path $InstallDir 'kcc-c2e.exe'
    $foundKcc = Get-Command kcc-c2e -ErrorAction SilentlyContinue
    $kccVersion = if (Test-Path $kcc) { Get-KccVersion $kcc } elseif ($foundKcc) { Get-KccVersion $foundKcc.Source } else { $null }
    if ($kccVersion -and $kccVersion -ge $KccMinimum) {
        Write-Host "kcc-c2e $kccVersion is already installed."
    } elseif ($PSCmdlet.ShouldProcess($KccReleaseApi, "Download kcc-c2e to $kcc")) {
        Write-Host 'Downloading kcc-c2e (about 90 MB)...'
        $architecture = if ($env:PROCESSOR_ARCHITECTURE -eq 'ARM64') { 'ARM64' } else { 'AMD64' }
        $release = Invoke-RestMethod -Uri $KccReleaseApi -UseBasicParsing
        $asset = $release.assets | Where-Object { $_.name -like "tool_cli_c2e_*_$architecture.exe" } | Select-Object -First 1
        if (-not $asset) {
            Write-Warning "No kcc-c2e for $architecture in the latest KCC release ($($release.tag_name)): install it yourself."
        } else {
            $temporary = [System.IO.Path]::ChangeExtension($kcc, 'download.exe')
            try {
                Invoke-WebRequest -Uri $asset.browser_download_url -OutFile $temporary -UseBasicParsing
                $downloaded = Get-KccVersion $temporary
                if (-not $downloaded -or $downloaded -lt $KccMinimum) {
                    throw "The downloaded kcc-c2e cannot be used: " + $(if ($downloaded) { "$downloaded is older than $KccMinimum." } else { $script:ToolProblem })
                }
                Move-Item -Force -Path $temporary -Destination $kcc
                Write-Host "kcc-c2e $downloaded installed."
            } finally {
                Remove-Item -Force -ErrorAction SilentlyContinue $temporary
            }
        }
    }
}
