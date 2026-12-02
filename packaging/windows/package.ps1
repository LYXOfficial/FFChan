#Requires -Version 5.1
<#
.SYNOPSIS
    Deploy, trim and archive the portable Windows bundle for FFChan.

.DESCRIPTION
    Runs windeployqt, ships the app-local MSVC runtime (so a clean Windows or
    Wine prefix without the VC++ redistributable still starts) and removes Qt
    payload FFChan never loads.

    Two archives are produced (matching the release policy):
      <base>.zip              - without FFmpeg (slim, requires system FFmpeg)
      <base>_with_ffmpeg.zip  - complete portable bundle (recommended)

.EXAMPLE
    pwsh -File packaging/windows/package.ps1 `
      -Binary build/src/FFChan.exe `
      -DistDir dist/FFChan-Windows-x64 `
      -ArchiveBase FFChan-nightly-windows-x64
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$Binary,
    [Parameter(Mandatory = $true)][string]$DistDir,
    [string]$ArchiveBase = "FFChan-windows",
    [string]$FfmpegDir = "",
    [string]$OutputDir = (Get-Location).Path,
    [string]$Windeployqt = "",
    [string]$SevenZip = "",
    [switch]$SkipDeploy,
    [switch]$NoSevenZip
)

$ErrorActionPreference = "Stop"

function Write-Step([string]$message) { Write-Host "package: $message" }
function Stop-Packaging([string]$message) { Write-Error "package: $message"; exit 1 }

function Get-TargetArch {
    if ($env:VSCMD_ARG_TGT_ARCH) { return $env:VSCMD_ARG_TGT_ARCH }
    switch ($env:PROCESSOR_ARCHITECTURE) {
        "ARM64" { return "arm64" }
        "AMD64" { return "x64" }
        "x86" { return "x86" }
        default { return "x64" }
    }
}

function Find-SevenZip {
    if ($SevenZip -and (Test-Path $SevenZip)) { return (Resolve-Path $SevenZip).Path }
    $candidates = @(
        (Join-Path $env:ProgramFiles "7-Zip\7z.exe")
    )
    if (${env:ProgramFiles(x86)}) {
        $candidates += (Join-Path ${env:ProgramFiles(x86)} "7-Zip\7z.exe")
    }
    foreach ($candidate in $candidates) {
        if ($candidate -and (Test-Path $candidate)) { return $candidate }
    }
    $command = Get-Command 7z.exe -ErrorAction SilentlyContinue
    if ($command) { return $command.Source }
    $command = Get-Command 7z -ErrorAction SilentlyContinue
    if ($command) { return $command.Source }
    return $null
}

function Find-CrtDirectory([string]$arch) {
    $candidates = @()
    if ($env:VCToolsRedistDir) {
        $candidates += (Join-Path $env:VCToolsRedistDir "$arch\Microsoft.VC143.CRT")
        $candidates += (Join-Path $env:VCToolsRedistDir "$arch\Microsoft.VC142.CRT")
    }
    if ($env:VCINSTALLDIR) {
        $redist = Join-Path $env:VCINSTALLDIR "Redist\MSVC"
        if (Test-Path $redist) {
            $candidates += Get-ChildItem $redist -Directory |
                Sort-Object Name -Descending |
                ForEach-Object {
                    Join-Path $_.FullName "$arch\Microsoft.VC143.CRT"
                    Join-Path $_.FullName "$arch\Microsoft.VC142.CRT"
                }
        }
    }
    foreach ($candidate in $candidates) {
        if ($candidate -and (Test-Path $candidate)) { return (Resolve-Path $candidate).Path }
    }
    return $null
}

function Remove-PathSilently([string]$path) {
    if (Test-Path $path) { Remove-Item -Recurse -Force $path -ErrorAction SilentlyContinue }
}

function Remove-FilesByPattern([string]$directory, [string]$pattern) {
    if (-not (Test-Path $directory)) { return }
    Get-ChildItem $directory -Filter $pattern -File -ErrorAction SilentlyContinue |
        ForEach-Object { Remove-Item -Force $_.FullName -ErrorAction SilentlyContinue }
}

# ---------------------------------------------------------------------------
# 1. Stage the executable
# ---------------------------------------------------------------------------
if (-not (Test-Path $Binary)) { Stop-Packaging "binary not found: $Binary" }
New-Item -ItemType Directory -Force -Path $DistDir | Out-Null
$DistDir = (Resolve-Path $DistDir).Path
New-Item -ItemType Directory -Force -Path $OutputDir | Out-Null
$OutputDir = (Resolve-Path $OutputDir).Path

$target = Join-Path $DistDir "FFChan.exe"
Copy-Item $Binary $target -Force
if (Test-Path "LICENSE.md") { Copy-Item "LICENSE.md" (Join-Path $DistDir "LICENSE.md") -Force }

# ---------------------------------------------------------------------------
# 2. windeployqt (Qt runtime, QML imports, plugins)
# ---------------------------------------------------------------------------
if (-not $SkipDeploy) {
    $deploy = $Windeployqt
    if (-not $deploy) {
        $command = Get-Command windeployqt.exe -ErrorAction SilentlyContinue
        if ($command) { $deploy = $command.Source }
    }
    if (-not $deploy) { Stop-Packaging "windeployqt.exe not found (pass -Windeployqt)" }

    Write-Step "windeployqt $deploy"
    & $deploy --qmldir qml --release --no-translations --no-system-d3d-compiler `
        --no-system-dxc-compiler --no-opengl-sw --compiler-runtime $target
    if ($LASTEXITCODE -ne 0) { Stop-Packaging "windeployqt failed with exit code $LASTEXITCODE" }
}

# ---------------------------------------------------------------------------
# 3. App-local MSVC runtime (self-contained on clean Windows / Wine)
# ---------------------------------------------------------------------------
$arch = Get-TargetArch
$crtDir = Find-CrtDirectory $arch
if ($crtDir) {
    Write-Step "copying MSVC runtime from $crtDir"
    Copy-Item (Join-Path $crtDir "*.dll") $DistDir -Force
} elseif (-not $SkipDeploy) {
    Write-Warning "package: VC redist directory not found; relying on windeployqt --compiler-runtime"
}
$runtimeNeeded = @("vcruntime140.dll", "vcruntime140_1.dll", "msvcp140.dll")
foreach ($dll in $runtimeNeeded) {
    if (-not (Test-Path (Join-Path $DistDir $dll))) {
        Write-Warning "package: $dll missing from the bundle (clean Windows may fail to start)"
    }
}

# Optional FFmpeg payload (the `_with_ffmpeg` archive). The untouched copy is
# the slim archive without FFmpeg.
if ($FfmpegDir) {
    if (-not (Test-Path $FfmpegDir)) { Stop-Packaging "ffmpeg bundle not found: $FfmpegDir" }
    $ffDest = Join-Path $DistDir "ffmpeg"
    Remove-Item -Recurse -Force $ffDest -ErrorAction SilentlyContinue
    Copy-Item -Recurse $FfmpegDir $ffDest
}

# ---------------------------------------------------------------------------
# 4. Remove payload FFChan never loads (FFChan forces the Basic Controls style)
# ---------------------------------------------------------------------------
$unusedQml = @(
    "qml/QtQuick/Controls/FluentWinUI3",
    "qml/QtQuick/Controls/Imagine",
    "qml/QtQuick/Controls/Material",
    "qml/QtQuick/Controls/Universal",
    "qml/QtQuick/Controls/Fusion",
    "qml/QtQuick/Controls/Windows",
    "qml/QtQuick/Controls/macOS",
    "qml/QtQuick/Controls/iOS",
    "qml/QtQuick/Controls/designer",
    "qml/QtQuick/NativeStyle",
    "qml/QtQuick/Dialogs",
    "qml/QtQuick/LocalStorage",
    "qml/QtQuick/Particles",
    "qml/QtQuick/Pdf",
    "qml/QtQuick/tooling",
    "qml/QtQuick/VectorImage",
    "qml/QtQuick/VirtualKeyboard",
    "qml/QtQuick/Timeline",
    "qml/QtQuick/Shapes/DesignHelpers"
)
foreach ($relative in $unusedQml) {
    Remove-PathSilently (Join-Path $DistDir $relative)
}

Remove-FilesByPattern $DistDir "Qt6QuickControls2Imagine.dll"
Remove-FilesByPattern $DistDir "Qt6QuickControls2Material.dll"
Remove-FilesByPattern $DistDir "Qt6QuickControls2Fusion.dll"
Remove-FilesByPattern $DistDir "Qt6QuickControls2Universal.dll"
Get-ChildItem $DistDir -Filter "*StyleImpl.dll" -File -ErrorAction SilentlyContinue |
    Where-Object { $_.Name -notmatch "BasicStyleImpl" } |
    ForEach-Object { Remove-Item -Force $_.FullName -ErrorAction SilentlyContinue }

# DirectX Shader Compiler is only needed for runtime HLSL compilation; FFChan
# ships pre-compiled .qsb shaders.
Remove-PathSilently (Join-Path $DistDir "dxcompiler.dll")
Remove-PathSilently (Join-Path $DistDir "dxil.dll")
Remove-PathSilently (Join-Path $DistDir "translations")

# Tooling-only metadata never read by the QML runtime.
Get-ChildItem $DistDir -Recurse -Filter "*.qmltypes" -File -ErrorAction SilentlyContinue |
    ForEach-Object { Remove-Item -Force $_.FullName -ErrorAction SilentlyContinue }

# ---------------------------------------------------------------------------
# 5. Sanity checks
# ---------------------------------------------------------------------------
$required = @(
    "FFChan.exe",
    "Qt6Core.dll",
    "Qt6Quick.dll",
    "Qt6Qml.dll",
    "platforms/qwindows.dll",
    "qml/QtQuick/qmldir",
    "qml/QtQuick/Controls/Basic/qmldir",
    "qml/QtQuick/Effects/qmldir"
)
foreach ($relative in $required) {
    if (-not (Test-Path (Join-Path $DistDir $relative))) {
        Stop-Packaging "deployment is missing $relative"
    }
}
$ffmpegExe = Join-Path $DistDir "ffmpeg/ffmpeg.exe"
if (Test-Path $ffmpegExe) {
    Write-Step "bundled ffmpeg: $ffmpegExe"
} else {
    Write-Warning "package: no bundled ffmpeg/ffmpeg.exe in $DistDir"
}

# ---------------------------------------------------------------------------
# 6. Archives: slim (no FFmpeg) + complete (with FFmpeg)
# ---------------------------------------------------------------------------
$zipPath = Join-Path $OutputDir "$ArchiveBase.zip"
$fullZipPath = Join-Path $OutputDir "${ArchiveBase}_with_ffmpeg.zip"
Remove-Item $zipPath, $fullZipPath -Force -ErrorAction SilentlyContinue
$sz = Find-SevenZip

function New-ZipArchive([string]$destination) {
    if ($sz) {
        Write-Step "creating $destination"
        & $sz a -tzip -mx=9 -mmt=on $destination "*" | Out-Null
        if ($LASTEXITCODE -ne 0) { Stop-Packaging "7z zip creation failed" }
    } else {
        Write-Step "creating $destination (Compress-Archive)"
        Compress-Archive -Path (Join-Path $DistDir "*") -DestinationPath $destination -CompressionLevel Optimal
    }
}

$ffmpegDir = Join-Path $DistDir "ffmpeg"
$stash = Join-Path ([System.IO.Path]::GetTempPath()) "ffchan-ffmpeg-stash"
$haveFfmpeg = Test-Path $ffmpegDir
Push-Location $DistDir
try {
    if ($haveFfmpeg) {
        # Temporarily hide FFmpeg so the slim archive stays small; restore it for
        # the complete archive and for the dist/ folder itself.
        Remove-Item -Recurse -Force $stash -ErrorAction SilentlyContinue
        Move-Item $ffmpegDir $stash -Force
        try { New-ZipArchive $zipPath } finally { Move-Item $stash $ffmpegDir -Force }
        New-ZipArchive $fullZipPath
    } else {
        Write-Warning "package: no ffmpeg/ directory in $DistDir; only creating the slim archive"
        New-ZipArchive $zipPath
    }
} finally {
    Pop-Location
}

# ---------------------------------------------------------------------------
# 7. Report
# ---------------------------------------------------------------------------
function Format-Size([long]$bytes) { "{0:N1} MB" -f ($bytes / 1MB) }
$bundleBytes = (Get-ChildItem $DistDir -Recurse -File | Measure-Object -Property Length -Sum).Sum
Write-Step "bundle: $(Format-Size $bundleBytes)"
foreach ($archive in @($zipPath, $fullZipPath)) {
    if (Test-Path $archive) {
        Write-Step "$([System.IO.Path]::GetFileName($archive)): $(Format-Size (Get-Item $archive).Length)"
    }
}
