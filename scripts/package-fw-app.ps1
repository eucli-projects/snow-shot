[CmdletBinding()]
param(
    [string]$OutDir = 'release-raw-artifact',
    [string]$StageDir = '',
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
    $packageArgs = @{
        Architecture = 'x64'
        StageOnly    = $true
        Parallelism  = $Parallelism
    }
    if ($SkipBuild) {
        $packageArgs.SkipBuild = $true
    }
    Write-Host "[package-fw-app] Running audited Snow Shot staging (Parallelism=$Parallelism, SkipBuild=$SkipBuild)..."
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
