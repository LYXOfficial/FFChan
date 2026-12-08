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
    [string]$Version = "v.dev",
    [switch]$SkipDeploy,
    [switch]$NoSevenZip,
    # Also produce the NSIS installer (see build-installer.ps1). The installer
    # embeds the FFmpeg component by default and lets the user opt out.
    [switch]$Installer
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

function Find-WindowsSdkTool([string]$exeName, [string]$arch) {
    $command = Get-Command $exeName -ErrorAction SilentlyContinue
    if ($command) { return $command.Source }

    $roots = @()
    if ($env:WindowsSdkDir) { $roots += (Join-Path $env:WindowsSdkDir "bin") }
    if (${env:ProgramFiles(x86)}) { $roots += (Join-Path ${env:ProgramFiles(x86)} "Windows Kits\10\bin") }
    if ($env:ProgramFiles) { $roots += (Join-Path $env:ProgramFiles "Windows Kits\10\bin") }

    $archOrder = @($arch, "x64", "arm64", "x86") | Select-Object -Unique
    foreach ($root in $roots) {
        if (-not $root -or -not (Test-Path $root)) { continue }
        $versions = Get-ChildItem $root -Directory -ErrorAction SilentlyContinue |
            Where-Object { $_.Name -match '^\d+\.\d+' } |
            Sort-Object Name -Descending
        foreach ($ver in $versions) {
            foreach ($a in $archOrder) {
                $candidate = Join-Path $ver.FullName "$a\$exeName"
                if (Test-Path $candidate) { return $candidate }
            }
        }
        foreach ($a in $archOrder) {
            $candidate = Join-Path $root "$a\$exeName"
            if (Test-Path $candidate) { return $candidate }
        }
    }
    return $null
}

function Get-MsixVersion([string]$rawVersion) {
    $display = $rawVersion -replace '^[vV]', ''
    $numbers = @()
    foreach ($part in ($display -split '[.\-+]')) {
        if ($part -match '^\d+$') { $numbers += [int]$part } else { break }
    }
    while ($numbers.Count -lt 4) { $numbers += 0 }
    $quad = $numbers[0..3]
    if (($quad[0] + $quad[1] + $quad[2] + $quad[3]) -eq 0) {
        return "1.0.0.0"
    }
    return ($quad -join '.')
}

function New-ShellSparsePackage([string]$distDir, [string]$arch, [string]$rawVersion) {
    $makeappx = Find-WindowsSdkTool "makeappx.exe" $arch
    $makepri = Find-WindowsSdkTool "makepri.exe" $arch
    $signtool = Find-WindowsSdkTool "signtool.exe" $arch
    if (-not $makeappx -or -not $signtool) {
        Write-Warning "package: makeappx.exe or signtool.exe not found; skipping FFChanShell.msix"
        return
    }

    $manifestTemplate = Join-Path $PSScriptRoot "AppxManifest.xml.in"
    $assetsDir = Join-Path $PSScriptRoot "assets"
    if (-not (Test-Path $manifestTemplate)) {
        Write-Warning "package: AppxManifest.xml.in missing; skipping FFChanShell.msix"
        return
    }

    $msixArch = if ($arch -eq "arm64") { "arm64" } else { "x64" }
    $msixVersion = Get-MsixVersion $rawVersion
    $stage = Join-Path ([System.IO.Path]::GetTempPath()) ("ffchan-shell-msix-" + [System.Guid]::NewGuid().ToString("N"))
    $priConfig = "$stage-priconfig.xml"
    $msixOut = Join-Path $distDir "FFChanShell.msix"
    $cerOut = Join-Path $distDir "FFChanShell.cer"
    $cert = $null

    try {
        New-Item -ItemType Directory -Force -Path (Join-Path $stage "Assets") | Out-Null
        $manifest = (Get-Content -LiteralPath $manifestTemplate -Raw -Encoding UTF8) `
            -replace '@VERSION@', $msixVersion `
            -replace '@ARCH@', $msixArch
        $manifestPath = Join-Path $stage "AppxManifest.xml"
        [System.IO.File]::WriteAllText($manifestPath, $manifest, (New-Object System.Text.UTF8Encoding($false)))

        Copy-Item (Join-Path $assetsDir "shell-store-logo.png") (Join-Path $stage "Assets\StoreLogo.png") -Force
        Copy-Item (Join-Path $assetsDir "shell-square-44.png") (Join-Path $stage "Assets\Square44x44Logo.png") -Force
        Copy-Item (Join-Path $assetsDir "shell-square-44.png") (Join-Path $stage "Assets\Square44x44Logo.targetsize-44_altform-unplated.png") -Force
        Copy-Item (Join-Path $assetsDir "shell-square-150.png") (Join-Path $stage "Assets\Square150x150Logo.png") -Force

        # Build resources.pri so Windows 11 Taskbar / Shell MRT can resolve
        # Square44x44Logo if any window associates with the FFChan.Shell identity.
        if ($makepri) {
            $priCfgOut = & $makepri createconfig /cf $priConfig /dq en-US /o 2>&1
            if ($LASTEXITCODE -ne 0) {
                $priCfgOut | ForEach-Object { Write-Host $_ }
                Stop-Packaging "makepri createconfig failed (exit code $LASTEXITCODE)"
            }
            $priNewOut = & $makepri new /pr $stage /cf $priConfig /mn $manifestPath /of (Join-Path $stage "resources.pri") /o 2>&1
            if ($LASTEXITCODE -ne 0) {
                $priNewOut | ForEach-Object { Write-Host $_ }
                Stop-Packaging "makepri new failed (exit code $LASTEXITCODE)"
            }
        } else {
            Write-Warning "package: makepri.exe not found; FFChanShell.msix will lack resources.pri"
        }

        Remove-Item $msixOut, $cerOut -Force -ErrorAction SilentlyContinue
        $makeappxOut = & $makeappx pack /o /h SHA256 /d $stage /p $msixOut /nv 2>&1
        if ($LASTEXITCODE -ne 0 -or -not (Test-Path $msixOut)) {
            $makeappxOut | ForEach-Object { Write-Host $_ }
            Stop-Packaging "makeappx failed to build FFChanShell.msix (exit code $LASTEXITCODE)"
        }

        $cert = New-SelfSignedCertificate -Type Custom -Subject "CN=FFChan" `
            -KeyUsage DigitalSignature -FriendlyName "FFChan Shell Signing" `
            -CertStoreLocation "Cert:\CurrentUser\My" `
            -NotAfter (Get-Date).AddYears(20) `
            -TextExtension @("2.5.29.37={text}1.3.6.1.5.5.7.3.3", "2.5.29.19={text}")
        Export-Certificate -Cert $cert -FilePath $cerOut -Type CERT | Out-Null
        $signtoolOut = & $signtool sign /fd SHA256 /s My /sha1 $cert.Thumbprint $msixOut 2>&1
        if ($LASTEXITCODE -ne 0) {
            $signtoolOut | ForEach-Object { Write-Host $_ }
            Stop-Packaging "signtool failed to sign FFChanShell.msix (exit code $LASTEXITCODE)"
        }
        Write-Step "bundled signed Windows 11 sparse package (FFChanShell.msix + FFChanShell.cer)"
    } finally {
        if ($cert -and $cert.Thumbprint) {
            Remove-Item ("Cert:\CurrentUser\My\" + $cert.Thumbprint) -Force -ErrorAction SilentlyContinue
        }
        Remove-PathSilently $priConfig
        Remove-PathSilently $stage
    }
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

# ---------------------------------------------------------------------------
# 1a. Scrub stale runtime config from the staging directory (defensive only)
# ---------------------------------------------------------------------------
# In portable mode FFChan writes ffchan_config.yaml / ffchan_history.json next
# to its executable, so running FFChan.exe from $DistDir leaves those files
# behind, and New-Item -Force happily reuses the directory on the next run.
# They must never reach a release archive: a bundled config would skip the
# first-run wizard and inherit the packing machine's paths and settings
# (see CONFIG.md). This is a safety net, not packaged content. Remove
# exactly these two flat files; never recurse and never touch anything else.
$staleConfigNames = @("ffchan_config.yaml", "ffchan_history.json")
$removedStale = @()
foreach ($name in $staleConfigNames) {
    $stale = Join-Path $DistDir $name
    if (-not (Test-Path -LiteralPath $stale -PathType Leaf)) { continue }
    Remove-Item -LiteralPath $stale -Force -ErrorAction SilentlyContinue
    if (Test-Path -LiteralPath $stale -PathType Leaf) {
        Write-Warning "package: could not remove stale $name from $DistDir; it would be archived"
    } else {
        $removedStale += $name
    }
}
if ($removedStale.Count -gt 0) {
    Write-Step "removed stale runtime config from staging: $($removedStale -join ', ')"
} else {
    Write-Step "no stale runtime config in staging"
}

$target = Join-Path $DistDir "FFChan.exe"
Copy-Item $Binary $target -Force

# Windows 11 context-menu handler (optional: without it only the classic menu
# is registered). It is built next to FFChan.exe and must stay next to it.
$arch = Get-TargetArch
$shellDll = Join-Path (Split-Path -Parent (Resolve-Path $Binary).Path) "FFChanShell.dll"
if (Test-Path $shellDll) {
    Copy-Item $shellDll (Join-Path $DistDir "FFChanShell.dll") -Force
    Write-Step "bundled Windows 11 context-menu handler"
    New-ShellSparsePackage $DistDir $arch $Version
} else {
    Write-Warning "package: FFChanShell.dll not found next to $Binary; the Windows 11 context menu will not be available"
}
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

# ---------------------------------------------------------------------------
# 8. Optional Windows installer (same payload, FFmpeg stays opt-out)
# ---------------------------------------------------------------------------
if ($Installer) {
    $archLabel = switch ($arch) {
        "arm64" { "arm64" }
        "x64" { "x64" }
        default { Stop-Packaging "the Windows installer supports x64 and arm64 only (got '$arch')" }
    }
    Write-Step "building installer ($archLabel, version $Version)"
    $installerScript = Join-Path $PSScriptRoot "build-installer.ps1"
    & $installerScript -DistDir $DistDir -Version $Version -Arch $archLabel -OutputDir $OutputDir
    if (-not $? -or ($null -ne $LASTEXITCODE -and $LASTEXITCODE -ne 0)) {
        Stop-Packaging "installer build failed"
    }
}
