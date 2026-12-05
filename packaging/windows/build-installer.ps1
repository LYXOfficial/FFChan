#Requires -Version 5.1
<#
.SYNOPSIS
    Build the FFChan Windows installer (NSIS) from a deployed portable payload.

.DESCRIPTION
    Consumes the directory produced by package.ps1 (FFChan.exe + windeployqt
    output + optional ffmpeg/) and writes a single branded setup executable.

    makensis is looked up on PATH, in the usual NSIS install locations, or in
    a cached portable copy. If none is found the official NSIS zip is
    downloaded once into %LOCALAPPDATA%\FFChan\build-tools.

.PARAMETER DistDir
    Staged portable payload (must contain FFChan.exe, Qt6Core.dll,
    platforms\qwindows.dll and qml\QtQuick\qmldir).

.PARAMETER Version
    Release version, e.g. v26.12.05.1. Also used in the output file name.

.PARAMETER Arch
    x64 (default) or arm64. Must match the payload.

.PARAMETER OutputDir
    Where the setup executable is written (default: current directory).

.PARAMETER Makensis
    Explicit makensis.exe path. Skips discovery and the portable download.

.PARAMETER NoFfmpeg
    Do not look for / expose the optional bundled FFmpeg component.

.EXAMPLE
    pwsh -File packaging/windows/build-installer.ps1 `
      -DistDir dist/FFChan-Windows-x64 -Version v26.12.05.1 -Arch x64
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$DistDir,
    [string]$Version = "v.dev",
    [ValidateSet("x64", "arm64")][string]$Arch = "x64",
    [string]$OutputDir = (Get-Location).Path,
    [string]$Makensis = "",
    [switch]$NoFfmpeg
)

$ErrorActionPreference = "Stop"

$ScriptDir = $PSScriptRoot
$NsisVersion = "3.11"

function Write-Step([string]$message) { Write-Host "installer: $message" }
function Stop-Build([string]$message) { Write-Error "installer: $message"; exit 1 }

# ---------------------------------------------------------------------------
# 1. Validate the payload
# ---------------------------------------------------------------------------
if (-not (Test-Path -LiteralPath $DistDir)) {
    Stop-Build "payload directory not found: $DistDir"
}
$DistDir = (Resolve-Path -LiteralPath $DistDir).Path

$required = @(
    "FFChan.exe",
    "Qt6Core.dll",
    "platforms\qwindows.dll",
    "qml\QtQuick\qmldir"
)
foreach ($relative in $required) {
    if (-not (Test-Path -LiteralPath (Join-Path $DistDir $relative))) {
        Stop-Build "payload is missing $relative (run packaging/windows/package.ps1 first)"
    }
}

# A portable run leaves the user's settings next to the executable. Shipping
# them would skip the first-run wizard and leak the packing machine's paths.
foreach ($stale in @("ffchan_config.yaml", "ffchan_history.json")) {
    if (Test-Path -LiteralPath (Join-Path $DistDir $stale)) {
        Stop-Build "refusing to package $stale; remove it from $DistDir first"
    }
}

$FfmpegPresent = 0
if (-not $NoFfmpeg) {
    if (Test-Path -LiteralPath (Join-Path $DistDir "ffmpeg\ffmpeg.exe")) {
        $FfmpegPresent = 1
    } else {
        Write-Step "no ffmpeg/ffmpeg.exe in the payload; the FFmpeg component will be hidden"
    }
}

# ---------------------------------------------------------------------------
# 2. Version strings (NSIS needs four numeric components)
# ---------------------------------------------------------------------------
$VersionDisplay = $Version -replace '^[vV]', ''
if ([string]::IsNullOrWhiteSpace($VersionDisplay)) { $VersionDisplay = "dev" }

$numbers = @()
foreach ($part in ($VersionDisplay -split '[.\-+]')) {
    if ($part -match '^\d+$') { $numbers += [int]$part } else { break }
}
if ($numbers.Count -eq 0) { $numbers = @(0) }
while ($numbers.Count -lt 4) { $numbers += 0 }
$VersionQuad = ($numbers[0..3] -join '.')

# ---------------------------------------------------------------------------
# 3. Locate makensis (or provision the portable compiler)
# ---------------------------------------------------------------------------
function Find-Makensis {
    $candidates = @()
    if ($Makensis) { $candidates += $Makensis }
    $command = Get-Command makensis.exe -ErrorAction SilentlyContinue
    if ($command) { $candidates += $command.Source }
    if (${env:ProgramFiles(x86)}) {
        $candidates += (Join-Path ${env:ProgramFiles(x86)} "NSIS\makensis.exe")
    }
    if ($env:ProgramFiles) {
        $candidates += (Join-Path $env:ProgramFiles "NSIS\makensis.exe")
    }
    if ($env:LOCALAPPDATA) {
        $candidates += (Join-Path $env:LOCALAPPDATA "Programs\NSIS\makensis.exe")
    }
    foreach ($candidate in $candidates) {
        if ($candidate -and (Test-Path -LiteralPath $candidate)) {
            return (Resolve-Path -LiteralPath $candidate).Path
        }
    }
    return $null
}

$MakensisPath = Find-Makensis
if (-not $MakensisPath) {
    $cache = Join-Path $env:LOCALAPPDATA "FFChan\build-tools"
    $extract = Join-Path $cache "nsis-$NsisVersion"
    $exe = Join-Path $extract "makensis.exe"
    if (-not (Test-Path -LiteralPath $exe)) {
        Write-Step "downloading NSIS $NsisVersion (portable, once)"
        New-Item -ItemType Directory -Force -Path $cache | Out-Null
        $zip = Join-Path $env:TEMP "nsis-$NsisVersion.zip"
        $url = "https://downloads.sourceforge.net/project/nsis/NSIS%203/$NsisVersion/nsis-$NsisVersion.zip"
        [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
        # SourceForge answers browser user agents (Invoke-WebRequest's default
        # UA starts with "Mozilla/5.0") with an HTML download page instead of
        # the file, which then breaks Expand-Archive. Request with a plain
        # downloader UA and verify the ZIP signature before unpacking.
        $downloaded = $false
        for ($attempt = 1; $attempt -le 3 -and -not $downloaded; $attempt++) {
            try {
                Invoke-WebRequest -Uri $url -OutFile $zip -UseBasicParsing -UserAgent "curl/8.10.1" -ErrorAction Stop
                $bytes = [System.IO.File]::ReadAllBytes($zip)
                $downloaded = $bytes.Length -ge 4 -and $bytes[0] -eq 0x50 -and $bytes[1] -eq 0x4B
            } catch {
                Start-Sleep -Seconds (2 * $attempt)
            }
        }
        if (-not $downloaded) {
            Remove-Item -LiteralPath $zip -Force -ErrorAction SilentlyContinue
            Stop-Build "NSIS download did not return a zip (network or SourceForge interstitial page); retry later or pass -Makensis <path>"
        }
        if (Test-Path -LiteralPath $extract) { Remove-Item -Recurse -Force $extract }
        Expand-Archive -Path $zip -DestinationPath $cache -Force
    }
    if (-not (Test-Path -LiteralPath $exe)) {
        Stop-Build "could not provision makensis; pass -Makensis <path>"
    }
    $MakensisPath = $exe
}
Write-Step "makensis: $MakensisPath"

# ---------------------------------------------------------------------------
# 4. Compile
# ---------------------------------------------------------------------------
New-Item -ItemType Directory -Force -Path $OutputDir | Out-Null
$OutputDir = (Resolve-Path -LiteralPath $OutputDir).Path
$OutFile = Join-Path $OutputDir "FFChan-$Version-windows-$Arch-setup.exe"

$script = Join-Path $ScriptDir "installer.nsi"
$arguments = @(
    "-INPUTCHARSET", "UTF8",
    "-DAPP_VERSION=$Version",
    "-DAPP_VERSION_DISPLAY=$VersionDisplay",
    "-DAPP_VERSION_QUAD=$VersionQuad",
    "-DAPP_ARCH=$Arch",
    "-DDIST_DIR=$DistDir",
    "-DOUT_FILE=$OutFile",
    "-DFFMPEG_PRESENT=$FfmpegPresent",
    $script
)

Write-Step "compiling $OutFile"
& $MakensisPath @arguments
if ($LASTEXITCODE -ne 0) {
    Stop-Build "makensis exited with code $LASTEXITCODE"
}
if (-not (Test-Path -LiteralPath $OutFile)) {
    Stop-Build "makensis reported success but $OutFile is missing"
}

$sizeMb = [math]::Round((Get-Item -LiteralPath $OutFile).Length / 1MB, 1)
$hash = (Get-FileHash -LiteralPath $OutFile -Algorithm SHA256).Hash.ToLowerInvariant()
Write-Step "wrote $OutFile ($sizeMb MB)"
Write-Step "sha256 $hash"
