[CmdletBinding()]
param(
    [string]$OutDir = 'release-raw-artifact',
    [string]$StageDir = '',
    [string]$MirrorStageDir = '',
    [ValidateRange(1, 256)][int]$Parallelism = 0,
    [switch]$SkipBuild
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$repoRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
if ($Parallelism -le 0) {
    $Parallelism = [math]::Max(2, [int]($env:NUMBER_OF_PROCESSORS ?? 4))
}

function Resolve-FromRepo([string]$InputPath) {
    if ([IO.Path]::IsPathRooted($InputPath)) {
        return [IO.Path]::GetFullPath($InputPath)
    }
    return [IO.Path]::GetFullPath((Join-Path $repoRoot $InputPath))
}

function New-DeterministicPortableZip {
    param(
        [Parameter(Mandatory = $true)][string]$SourceDir,
        [Parameter(Mandatory = $true)][string]$DestinationZip
    )
    Add-Type -AssemblyName System.IO.Compression
    if (Test-Path -LiteralPath $DestinationZip) {
        Remove-Item -LiteralPath $DestinationZip -Force
    }
    $destParent = Split-Path -Parent $DestinationZip
    New-Item -ItemType Directory -Force -Path $destParent | Out-Null

    $stream = [IO.File]::Open($DestinationZip, [IO.FileMode]::CreateNew)
    try {
        $archive = [IO.Compression.ZipArchive]::new($stream, [IO.Compression.ZipArchiveMode]::Create, $false)
        try {
            $epoch = [DateTimeOffset]::new(2000, 1, 1, 0, 0, 0, [TimeSpan]::Zero)
            $files = @(Get-ChildItem -LiteralPath $SourceDir -File -Recurse | Sort-Object FullName)
            foreach ($file in $files) {
                $rel = [IO.Path]::GetRelativePath($SourceDir, $file.FullName).Replace('\', '/')
                $entry = $archive.CreateEntry($rel, [IO.Compression.CompressionLevel]::Optimal)
                $entry.LastWriteTime = $epoch
                $inStream = [IO.File]::OpenRead($file.FullName)
                $outStream = $entry.Open()
                try { $inStream.CopyTo($outStream) }
                finally { $outStream.Dispose(); $inStream.Dispose() }
            }
        }
        finally { $archive.Dispose() }
    }
    finally { $stream.Dispose() }
}

# 1. Verify FastWindow manifest & version single-source-of-truth first.
$verRaw = & node (Join-Path $PSScriptRoot 'fw-version.mjs') --check --root $repoRoot
if ($LASTEXITCODE -ne 0) {
    throw "FastWindow version & manifest consistency check failed ($LASTEXITCODE)."
}
$verInfo = ($verRaw | Out-String).Trim() | ConvertFrom-Json
$appId = [string]$verInfo.id
$version = [string]$verInfo.version
$winExe = [string]$verInfo.windowsExecutable

# 2. Run audited upstream staging unless an explicit pre-staged directory was supplied.
if ([string]::IsNullOrWhiteSpace($StageDir)) {
    if (-not $SkipBuild) {
        . (Join-Path $PSScriptRoot 'snow-build-environment.ps1')
        . (Join-Path $PSScriptRoot 'snow-build-cache.ps1')
        $releasePreset = 'snow-shot-msvc-release'
        $buildDirectory = Resolve-FromRepo "build/$releasePreset"
        $ocrManifestPath = Resolve-FromRepo 'snow_shot/packaging/snow-shot-ocr-asset-manifest.json'
        $ocrManifestForward = $ocrManifestPath.Replace('\', '/')
        $buildEnv = Set-SnowBuildEnvironment -Preset $releasePreset
        $fingerprint = Get-SnowConfigureFingerprint -Preset $releasePreset -BuildEnvironment $buildEnv
        $cachePath = Join-Path $buildDirectory 'CMakeCache.txt'
        $disableLtcg = ($env:SNOW_DISABLE_LTCG -eq '1')
        $expectedDisableLtcg = if ($disableLtcg) { 'ON' } else { 'OFF' }
        $baseTriplets = (Resolve-FromRepo 'cmake/vcpkg-overlay-triplets').Replace('\', '/')
        $fastTriplets = (Resolve-FromRepo 'cmake/vcpkg-overlay-triplets-fast').Replace('\', '/')
        $expectedOverlayTriplets = if ($disableLtcg) { "$fastTriplets;$baseTriplets" } else { $baseTriplets }
        $cacheReady = (Test-SnowConfigureState -BuildDirectory $buildDirectory -Fingerprint $fingerprint) -and
            (Test-Path -LiteralPath $cachePath -PathType Leaf)
        if ($cacheReady) {
            $cacheLines = Get-Content -LiteralPath $cachePath
            $hasManifest = ($cacheLines -contains "SNOW_SHOT_OCR_ASSET_MANIFEST:FILEPATH=$ocrManifestForward") -or
                ($cacheLines -contains "SNOW_SHOT_OCR_ASSET_MANIFEST:FILEPATH=$ocrManifestPath")
            $hasReleaseContract = ($cacheLines -contains 'SNOW_APPS_ENABLE_RELEASE_OPTIMIZATION:BOOL=ON') -and
                ($cacheLines -contains 'SNOW_APPS_ENABLE_RELEASE_SIZE_OPTIMIZATION:BOOL=ON') -and
                ($cacheLines -contains "SNOW_APPS_DISABLE_LTCG:BOOL=$expectedDisableLtcg") -and
                (($cacheLines -contains "VCPKG_OVERLAY_TRIPLETS:STRING=$expectedOverlayTriplets") -or
                 ($cacheLines -contains "VCPKG_OVERLAY_TRIPLETS:UNINITIALIZED=$expectedOverlayTriplets"))
            $cacheReady = $hasManifest -and $hasReleaseContract
        }
        if ($cacheReady) {
            Write-Host "[package-fw-app] CMake configuration fingerprint unchanged (LTCG=$(-not $disableLtcg)) — skipping configure and building snow_shot incrementally."
        } else {
            $configureArgs = @(Get-SnowConfigureArguments -Preset $releasePreset -BuildDirectory $buildDirectory)
            $configureArgs += @(
                "-DSNOW_SHOT_OCR_ASSET_MANIFEST=$ocrManifestForward",
                '-DSNOW_APPS_ENABLE_RELEASE_OPTIMIZATION=ON',
                '-DSNOW_APPS_ENABLE_RELEASE_SIZE_OPTIMIZATION=ON',
                "-DSNOW_APPS_DISABLE_LTCG=$expectedDisableLtcg",
                "-DVCPKG_OVERLAY_TRIPLETS:STRING=$expectedOverlayTriplets"
            )
            Write-Host "[package-fw-app] Configuring $releasePreset for FastWindow target snow_shot (LTCG=$(-not $disableLtcg))..."
            & cmake @configureArgs
            if ($LASTEXITCODE -ne 0) {
                throw "Snow Shot release configuration failed ($LASTEXITCODE)."
            }
            Save-SnowConfigureState -BuildDirectory $buildDirectory -Fingerprint $fingerprint
        }
        # If an older build cache omitted required release PDBs, remove only the paired
        # executable so MSBuild/Cargo relinks incrementally from cached objects instead of failing
        # collect-snow-shot-symbols.ps1.
        $requiredExePdbPairs = @(
            @{
                Exes = @((Join-Path $buildDirectory 'snow_shot\Release\snow_shot.exe'))
                Pdb  = (Join-Path $buildDirectory 'snow_shot\Release\snow_shot.pdb')
            },
            @{
                Exes = @(
                    (Join-Path $buildDirectory 'snow_shot\Release\snow-shot-updater.exe'),
                    (Join-Path $buildDirectory 'cargo\x86_64-pc-windows-msvc\release-size\snow-shot-updater.exe')
                )
                Pdb  = (Join-Path $buildDirectory 'cargo\x86_64-pc-windows-msvc\release-size\snow_shot_updater.pdb')
            }
        )
        foreach ($pair in $requiredExePdbPairs) {
            if (-not (Test-Path -LiteralPath $pair.Pdb -PathType Leaf)) {
                foreach ($exePath in $pair.Exes) {
                    if (Test-Path -LiteralPath $exePath -PathType Leaf) {
                        Write-Host "[package-fw-app] Missing required PDB '$($pair.Pdb)' for cached executable; removing '$exePath' to trigger incremental relink."
                        Remove-Item -LiteralPath $exePath -Force
                    }
                }
            }
        }
        # FastWindow ships snow_shot.exe only; building only snow_shot avoids compiling the unused
        # snow_shot_mini target (~32 min cold & ~40% of build-tree cache) while keeping upstream
        # package-snow-shot.ps1 untouched for full audited staging and verification.
        Write-Host "[package-fw-app] Building Release target snow_shot (Parallelism=$Parallelism)..."
        & cmake --build $buildDirectory --config Release --target snow_shot --parallel $Parallelism
        if ($LASTEXITCODE -ne 0) {
            throw "Snow Shot release build failed ($LASTEXITCODE)."
        }
    }

    $packageArgs = @{
        Architecture = 'x64'
        StageOnly    = $true
        SkipBuild    = $true
        Parallelism  = $Parallelism
    }
    Write-Host "[package-fw-app] Running audited Snow Shot staging (StageOnly + SkipBuild, Parallelism=$Parallelism)..."
    & (Join-Path $PSScriptRoot 'package-snow-shot.ps1') @packageArgs
    if ($LASTEXITCODE -ne 0) {
        throw "Upstream package-snow-shot.ps1 staging failed ($LASTEXITCODE)."
    }
    $resolvedStage = Resolve-FromRepo "artifacts/snow-shot-$version-portable-stage"
} else {
    $resolvedStage = Resolve-FromRepo $StageDir
}

if (-not (Test-Path -LiteralPath $resolvedStage -PathType Container)) {
    throw "Expected portable stage directory does not exist: $resolvedStage"
}

# 3. Validate FastWindow flat portable package contract before zipping.
$requiredRelPaths = @(
    $winExe,
    'share/snow-shot/licenses/LICENSES.txt',
    'bin/__data_directory'
)
foreach ($rel in $requiredRelPaths) {
    $full = Join-Path $resolvedStage $rel
    if (-not (Test-Path -LiteralPath $full -PathType Leaf)) {
        throw "Portable stage is missing required file '$rel': $full"
    }
}

$reservedTopDirs = @('data', 'package', 'webview2')
foreach ($entry in @(Get-ChildItem -LiteralPath $resolvedStage -Force)) {
    if ($entry.Name.ToLowerInvariant() -in $reservedTopDirs) {
        throw "Portable stage contains FastWindow reserved top-level entry '$($entry.Name)' without exemption."
    }
}

if (-not [string]::IsNullOrWhiteSpace($MirrorStageDir)) {
    $resolvedMirror = Resolve-FromRepo $MirrorStageDir
    $mirrorNorm = $resolvedMirror.TrimEnd([IO.Path]::DirectorySeparatorChar, [IO.Path]::AltDirectorySeparatorChar)
    $stageNorm = $resolvedStage.TrimEnd([IO.Path]::DirectorySeparatorChar, [IO.Path]::AltDirectorySeparatorChar)
    $repoNorm = $repoRoot.TrimEnd([IO.Path]::DirectorySeparatorChar, [IO.Path]::AltDirectorySeparatorChar)
    if ($mirrorNorm -ieq $repoNorm) {
        throw "Refusing to reset repository root as MirrorStageDir: $resolvedMirror"
    }
    if ($mirrorNorm -ieq $stageNorm -or
        $stageNorm.StartsWith($mirrorNorm + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase)) {
        throw "MirrorStageDir cannot equal or contain the source stage directory: $resolvedMirror"
    }
    if (Test-Path -LiteralPath $resolvedMirror) {
        Remove-Item -LiteralPath $resolvedMirror -Recurse -Force
    }
    New-Item -ItemType Directory -Force -Path $resolvedMirror | Out-Null
    foreach ($item in @(Get-ChildItem -LiteralPath $resolvedStage -Force)) {
        Copy-Item -LiteralPath $item.FullName -Destination $resolvedMirror -Recurse -Force
    }
}

# 4. Pack deterministic raw Windows ZIP for fast-window-release-workflows.
$resolvedOutDir = Resolve-FromRepo $OutDir
$zipName = "$appId-$version-windows-x64.zip"
$zipPath = Join-Path $resolvedOutDir $zipName
New-DeterministicPortableZip -SourceDir $resolvedStage -DestinationZip $zipPath

$zipItem = Get-Item -LiteralPath $zipPath
if ($zipItem.Length -le 0) {
    throw "Generated ZIP is empty: $zipPath"
}
$sha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $zipPath).Hash.ToLowerInvariant()

$result = [ordered]@{
    appId     = $appId
    version   = $version
    zipName   = $zipName
    zipPath   = $zipPath
    sha256    = $sha256
    sizeBytes = [long]$zipItem.Length
    stageDir  = $resolvedStage
}
Write-Output ($result | ConvertTo-Json -Compress)
