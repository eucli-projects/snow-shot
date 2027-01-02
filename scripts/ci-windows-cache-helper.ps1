[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [ValidateSet(
        'probe-host',
        'compute-qt-abi-key',
        'assert-vcpkg-no-ltcg',
        'prefetch-cargo-workspaces',
        'restore-git-mtimes',
        'prune-vcpkg-for-cache',
        'prune-qt-temp',
        'prune-build-for-cache',
        'report-dir-size'
    )]
    [string]$Action,
    [string]$Path = '',
    [string]$Label = ''
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$repoRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))

function Get-DirectorySizeMiB([string]$TargetPath) {
    if (-not (Test-Path -LiteralPath $TargetPath)) { return 0.0 }
    $files = @(Get-ChildItem -LiteralPath $TargetPath -Recurse -File -Force -ErrorAction SilentlyContinue)
    if ($files.Count -eq 0) { return 0.0 }
    $measure = $files | Measure-Object -Property Length -Sum
    if ($null -eq $measure -or $null -eq $measure.Sum) { return 0.0 }
    return [math]::Round(($measure.Sum / 1MB), 1)
}

function Remove-IfExists([string]$TargetPath) {
    if (Test-Path -LiteralPath $TargetPath) {
        Remove-Item -LiteralPath $TargetPath -Recurse -Force -ErrorAction SilentlyContinue
    }
}

switch ($Action) {
    'probe-host' {
        . (Join-Path $PSScriptRoot 'snow-build-environment.ps1')
        $msvcBin = Add-SnowMsvcToolsToPath -Architecture x64
        $cmakeCmd = Get-Command cmake -ErrorAction SilentlyContinue
        $cmakeVer = if ($cmakeCmd) { (& $cmakeCmd.Source --version | Select-Object -First 1) } else { '<missing>' }
        $cmakeOk = $false
        if ($cmakeVer -match 'cmake version (\d+)\.(\d+)') {
            $cmakeOk = ([int]$Matches[1] -gt 4) -or ([int]$Matches[1] -eq 4 -and [int]$Matches[2] -ge 2)
        }
        # Pin to 1.98.1 (>= build-toolchain.json rustMinimum 1.97.1, before Rust 1.99
        # deprecated Atomic::fetch_update which breaks upstream -Dwarnings builds).
        $pinnedRustVersion = '1.98.1'
        $rustcCmd = Get-Command rustc -ErrorAction SilentlyContinue
        $rustcVer = if ($rustcCmd) { (& $rustcCmd.Source --version) } else { '<missing>' }
        $rustOk = $rustcVer -match "^rustc $([regex]::Escape($pinnedRustVersion))\b"
        . (Join-Path $PSScriptRoot 'snow-ocr-toolchain.ps1')
        $ocrToolchain = Get-SnowOcrToolchain
        $ninjaCmd = Get-Command ninja -ErrorAction SilentlyContinue
        $ninjaVer = if ($ninjaCmd) { (& $ninjaCmd.Source --version) } else { '<missing>' }
        $clangCmd = Get-Command clang -ErrorAction SilentlyContinue
        $libclangProbe = @(
            $env:LIBCLANG_PATH,
            $(if ($env:VCINSTALLDIR) { Join-Path $env:VCINSTALLDIR 'Tools\Llvm\x64\bin' }),
            $(if ($env:VCINSTALLDIR) { Join-Path $env:VCINSTALLDIR 'Tools\Llvm\bin' }),
            $(if ($clangCmd) { Split-Path -Parent $clangCmd.Source }),
            'C:\Program Files\LLVM\bin'
        ) | Where-Object {
            if (-not $_) { return $false }
            $dll = Join-Path $_ 'libclang.dll'
            if (-not (Test-Path -LiteralPath $dll -PathType Leaf)) { return $false }
            try { return (Get-SnowPeMachine -Path $dll) -eq 0x8664 } catch { return $false }
        } | Select-Object -First 1
        $drives = Get-PSDrive -PSProvider FileSystem | Where-Object { $_.Name -in @('C', 'D') } |
            ForEach-Object { "$($_.Name): free=$([math]::Round($_.Free/1GB, 1))GB" }

        Write-Host "[cache-audit] Host CPU cores: $env:NUMBER_OF_PROCESSORS | Drives: $($drives -join ', ')"
        Write-Host "[cache-audit] Build mode: $(if ($env:SNOW_DISABLE_LTCG -eq '1') { 'fast (no-LTCG, -O2)' } else { 'ltcg (full whole-program optimization)' })"
        Write-Host "[cache-audit] MSVC toolset: $env:VCToolsVersion ($msvcBin)"
        Write-Host "[cache-audit] CMake: $cmakeVer (meets >=4.2: $cmakeOk) | Ninja: $ninjaVer"
        Write-Host "[cache-audit] Rust: $rustcVer (matches pin ${pinnedRustVersion}: $rustOk) | OCR nightly pin: $ocrToolchain | libclang(x64): $(if ($libclangProbe) { $libclangProbe } else { '<missing>' })"

        if ($libclangProbe -and $env:GITHUB_ENV) {
            "LIBCLANG_PATH=$libclangProbe" | Out-File -FilePath $env:GITHUB_ENV -Encoding utf8 -Append
        }

        if ($env:GITHUB_OUTPUT) {
            "cmake_ok=$($cmakeOk.ToString().ToLowerInvariant())" | Out-File -FilePath $env:GITHUB_OUTPUT -Encoding utf8 -Append
            "rust_ok=$($rustOk.ToString().ToLowerInvariant())" | Out-File -FilePath $env:GITHUB_OUTPUT -Encoding utf8 -Append
            "pinned_rust_version=$pinnedRustVersion" | Out-File -FilePath $env:GITHUB_OUTPUT -Encoding utf8 -Append
            "msvc_version=$($env:VCToolsVersion)" | Out-File -FilePath $env:GITHUB_OUTPUT -Encoding utf8 -Append
            "ocr_toolchain=$ocrToolchain" | Out-File -FilePath $env:GITHUB_OUTPUT -Encoding utf8 -Append
        }
    }

    'compute-qt-abi-key' {
        $prefix = Join-Path $repoRoot '.tools\vcpkg\installed\static\x64-windows-static'
        $abiFiles = @(
            (Join-Path $prefix 'share\zlib\vcpkg_abi_info.txt'),
            (Join-Path $prefix 'share\libpng\vcpkg_abi_info.txt')
        )
        foreach ($f in $abiFiles) {
            if (-not (Test-Path -LiteralPath $f -PathType Leaf)) {
                throw "Missing vcpkg ABI info required for static Qt cache key: $f"
            }
        }
        $parts = foreach ($f in $abiFiles) {
            "$(Split-Path -Leaf (Split-Path -Parent $f)):$((Get-FileHash -Algorithm SHA256 -LiteralPath $f).Hash.ToLowerInvariant())"
        }
        $raw = [Text.Encoding]::UTF8.GetBytes(($parts -join '|'))
        $abiHash = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($raw)).ToLowerInvariant().Substring(0, 16)
        Write-Host "[cache-audit] Static Qt dependency ABI hash (zlib+libpng): $abiHash"
        if ($env:GITHUB_OUTPUT) {
            "qt_abi_hash=$abiHash" | Out-File -FilePath $env:GITHUB_OUTPUT -Encoding utf8 -Append
        }
    }

    'assert-vcpkg-no-ltcg' {
        if ($env:SNOW_DISABLE_LTCG -ne '1') {
            Write-Host "[cache-audit] LTCG enabled — skipping vcpkg no-LTCG bitcode assertion."
            break
        }
        . (Join-Path $PSScriptRoot 'snow-build-environment.ps1')
        $msvcBin = Add-SnowMsvcToolsToPath -Architecture x64
        $dumpbin = Join-Path $msvcBin 'dumpbin.exe'
        $libDir = Join-Path $repoRoot '.tools\vcpkg\installed\static\x64-windows-static\lib'
        if (-not (Test-Path -LiteralPath $libDir -PathType Container)) {
            throw "Expected static vcpkg lib directory missing for no-LTCG check: $libDir"
        }
        $candidates = @(Get-ChildItem -LiteralPath $libDir -Filter '*.lib' -File |
            Where-Object { $_.Name -match '^(?:zlib|minizip|avcodec|swresample|libpng|x264)' } |
            Sort-Object Name)
        if ($candidates.Count -eq 0) {
            throw "No matching static vcpkg .lib files found under $libDir for no-LTCG check."
        }
        $offenders = [Collections.Generic.List[string]]::new()
        foreach ($lib in $candidates) {
            $out = (& $dumpbin /nologo /headers $lib.FullName 2>&1 | Out-String)
            if ($LASTEXITCODE -ne 0) {
                throw "dumpbin /headers failed for $($lib.FullName) ($LASTEXITCODE)"
            }
            # MSVC /GL writes an anonymous object header with the LTCG CLSID
            # {0CB3FE38-D9A5-4DAB-AC9B-D6B6222653C2} (distinct from /bigobj CLSID).
            if ($out -match '0CB3FE38-D9A5-4DAB-AC9B-D6B6222653C2') {
                $offenders.Add($lib.Name)
            }
        }
        if ($offenders.Count -gt 0) {
            throw "Fast no-LTCG build detected /GL bitcode inside static vcpkg libraries: $($offenders -join ', ')"
        }
        $checkedNames = @($candidates | ForEach-Object { $_.Name })
        Write-Host "[cache-audit] Verified zero /GL LTCG bitcode in $($candidates.Count) vcpkg static libraries ($($checkedNames -join ', '))."
    }

    'prefetch-cargo-workspaces' {
        . (Join-Path $PSScriptRoot 'snow-ocr-toolchain.ps1')
        $ocrToolchain = Get-SnowOcrToolchain
        $manifests = @(
            @{ Path = (Join-Path $repoRoot 'snow_rust_ffi\Cargo.toml'); Toolchain = '' },
            @{ Path = (Join-Path $repoRoot 'snow-crates\crates\snow-ocr-process\Cargo.toml'); Toolchain = "+$ocrToolchain" },
            @{ Path = (Join-Path $repoRoot 'snow_shot\rust\snow-shot-mcp\Cargo.toml'); Toolchain = '' },
            @{ Path = (Join-Path $repoRoot 'snow_shot\rust\snow-shot-updater\Cargo.toml'); Toolchain = '' }
        )
        $sw = [Diagnostics.Stopwatch]::StartNew()
        foreach ($entry in $manifests) {
            $cargoArgs = @()
            if ($entry.Toolchain) { $cargoArgs += $entry.Toolchain }
            $cargoArgs += @('fetch', '--locked', '--manifest-path', $entry.Path)
            Write-Host "[cache-audit] Prefetching Cargo workspace: $($entry.Path)"
            & cargo @cargoArgs
            if ($LASTEXITCODE -ne 0) {
                throw "cargo fetch --locked failed for $($entry.Path) ($LASTEXITCODE)"
            }
        }
        $sw.Stop()
        Write-Host "[cache-audit] Prefetched all 4 Cargo workspaces (incl. offline metadata deps) in $([math]::Round($sw.Elapsed.TotalSeconds, 1))s"
    }

    'restore-git-mtimes' {
        $targetRepo = if (-not [string]::IsNullOrWhiteSpace($Path)) {
            [IO.Path]::GetFullPath($Path)
        } else {
            $repoRoot
        }
        $sw = [Diagnostics.Stopwatch]::StartNew()
        $fileEpochs = @{}
        $currentEpoch = $null
        $oldestEpoch = $null
        $logLines = & git -C $targetRepo -c core.quotepath=false log --format="__COMMIT__ %ct" --name-only
        if ($LASTEXITCODE -ne 0) { throw "git log failed in $targetRepo ($LASTEXITCODE)" }
        foreach ($line in $logLines) {
            if ([string]::IsNullOrWhiteSpace($line)) { continue }
            if ($line.StartsWith('__COMMIT__ ')) {
                $currentEpoch = [long]$line.Substring(11).Trim()
                $oldestEpoch = $currentEpoch
                continue
            }
            if ($null -ne $currentEpoch -and -not $fileEpochs.ContainsKey($line)) {
                $fileEpochs[$line] = $currentEpoch
            }
        }
        if ($null -eq $oldestEpoch) {
            throw "No commits found while restoring git mtimes in $targetRepo"
        }
        $trackedFiles = & git -C $targetRepo -c core.quotepath=false ls-files
        if ($LASTEXITCODE -ne 0) { throw "git ls-files failed in $targetRepo ($LASTEXITCODE)" }
        $updated = 0
        foreach ($rel in $trackedFiles) {
            if ([string]::IsNullOrWhiteSpace($rel)) { continue }
            $full = Join-Path $targetRepo ($rel.Replace('/', [IO.Path]::DirectorySeparatorChar))
            if (-not (Test-Path -LiteralPath $full -PathType Leaf)) { continue }
            $epoch = if ($fileEpochs.ContainsKey($rel)) { $fileEpochs[$rel] } else { $oldestEpoch }
            [IO.File]::SetLastWriteTimeUtc($full, [DateTimeOffset]::FromUnixTimeSeconds($epoch).UtcDateTime)
            $updated++
        }
        $submodules = @(& git -C $targetRepo submodule status --recursive 2>$null)
        $subUpdated = 0
        foreach ($subLine in $submodules) {
            if ($subLine -match '^\s*[-+U ]?[0-9a-f]{40}\s+(\S+)') {
                $subRel = $Matches[1]
                $subDir = Join-Path $targetRepo ($subRel.Replace('/', [IO.Path]::DirectorySeparatorChar))
                if (-not (Test-Path -LiteralPath $subDir -PathType Container)) { continue }
                $subEpochRaw = (& git -C $subDir log -1 --format=%ct 2>$null | Select-Object -First 1)
                if ($LASTEXITCODE -ne 0 -or [string]::IsNullOrWhiteSpace($subEpochRaw)) { continue }
                $subUtc = [DateTimeOffset]::FromUnixTimeSeconds([long]$subEpochRaw.Trim()).UtcDateTime
                $subFiles = @(& git -C $subDir -c core.quotepath=false ls-files 2>$null)
                foreach ($sf in $subFiles) {
                    if ([string]::IsNullOrWhiteSpace($sf)) { continue }
                    $fullSub = Join-Path $subDir ($sf.Replace('/', [IO.Path]::DirectorySeparatorChar))
                    if (Test-Path -LiteralPath $fullSub -PathType Leaf) {
                        [IO.File]::SetLastWriteTimeUtc($fullSub, $subUtc)
                        $subUpdated++
                    }
                }
            }
        }
        $sw.Stop()
        Write-Host "[cache-audit] Restored deterministic git commit mtimes: root=$updated files, submodules=$subUpdated files in $([math]::Round($sw.Elapsed.TotalSeconds, 2))s"
    }

    'prune-vcpkg-for-cache' {
        $vcpkgRoot = Join-Path $repoRoot '.tools\vcpkg'
        foreach ($junk in @('downloads', 'buildtrees', 'packages')) {
            Remove-IfExists (Join-Path $vcpkgRoot $junk)
        }
        $sizeMiB = Get-DirectorySizeMiB $vcpkgRoot
        Write-Host "[cache-audit] Pruned .tools/vcpkg ready for cache save: $sizeMiB MiB"
    }

    'prune-qt-temp' {
        if (-not [string]::IsNullOrWhiteSpace($env:RUNNER_TEMP)) {
            Get-ChildItem -LiteralPath $env:RUNNER_TEMP -Directory -ErrorAction SilentlyContinue |
                Where-Object { $_.Name -like 'snow-qt-*' -or $_.Name -like 'qt-build-*' } |
                ForEach-Object { Remove-IfExists $_.FullName }
        }
        $qtPrefix = Join-Path $repoRoot '.tools\qt\6.12.0\msvc2026_64_static'
        $sizeMiB = Get-DirectorySizeMiB $qtPrefix
        Write-Host "[cache-audit] Pruned Qt temp build dirs; static Qt kit size: $sizeMiB MiB"
    }

    'prune-build-for-cache' {
        $buildDir = Join-Path $repoRoot 'build\snow-shot-msvc-release'
        $mainExe = Join-Path $buildDir 'snow_shot\Release\snow_shot.exe'
        $hasExe = Test-Path -LiteralPath $mainExe -PathType Leaf
        if (Test-Path -LiteralPath $buildDir -PathType Container) {
            # Drop non-incremental packaging temp stages & symbol ZIPs while keeping vc*.pdb
            # (MSBuild incremental compile DBs), cargo/**/*.pdb (Cargo output fingerprints for
            # snow-ocr-process / build scripts), and snow_shot.pdb / snow_shot_updater.pdb
            # (required by collect-snow-shot-symbols.ps1 on warm no-rebuild runs).
            $cargoBuildRoot = (Join-Path $buildDir 'cargo') + [IO.Path]::DirectorySeparatorChar
            Get-ChildItem -LiteralPath $buildDir -Directory -ErrorAction SilentlyContinue |
                Where-Object {
                    $_.Name -like 'ocr-runtime-prepare-*' -or
                    $_.Name -eq 'symbols' -or
                    $_.Name -like 'symbols-*' -or
                    $_.Name -eq '_CPack_Packages'
                } |
                ForEach-Object { Remove-IfExists $_.FullName }
            Get-ChildItem -LiteralPath $buildDir -File -ErrorAction SilentlyContinue |
                Where-Object { $_.Name -like '*-symbols-*.zip*' -or $_.Name -like 'snow-ocr-runtime-*.zip*' } |
                Remove-Item -Force -ErrorAction SilentlyContinue
            Get-ChildItem -LiteralPath $buildDir -Recurse -File -Include '*.pdb', '*.ipdb', '*.iobj' -ErrorAction SilentlyContinue |
                Where-Object {
                    -not $_.FullName.StartsWith($cargoBuildRoot, [StringComparison]::OrdinalIgnoreCase) -and
                    $_.Name -notlike 'vc*.pdb' -and
                    $_.Name -ine 'snow_shot.pdb' -and
                    $_.Name -ine 'snow_shot_updater.pdb'
                } |
                Remove-Item -Force -ErrorAction SilentlyContinue

            # Report top-10 largest top-level & cargo subdirectories for cache-size optimization.
            $breakdown = @(Get-ChildItem -LiteralPath $buildDir -Directory -ErrorAction SilentlyContinue | ForEach-Object {
                [pscustomobject]@{ Name = $_.Name; SizeMiB = (Get-DirectorySizeMiB $_.FullName) }
            } | Sort-Object SizeMiB -Descending | Select-Object -First 10)
            $summary = ($breakdown | ForEach-Object { "$($_.Name)=$($_.SizeMiB)MiB" }) -join ', '
            Write-Host "[cache-audit] L6 top subdirs: $summary"
        }
        $sizeMiB = Get-DirectorySizeMiB $buildDir
        Write-Host "[cache-audit] Pruned build/snow-shot-msvc-release ready for cache save: $sizeMiB MiB (has_exe=$hasExe)"
        if ($env:GITHUB_OUTPUT) {
            "has_exe=$($hasExe.ToString().ToLowerInvariant())" | Out-File -FilePath $env:GITHUB_OUTPUT -Encoding utf8 -Append
        }
    }

    'report-dir-size' {
        $target = if ([IO.Path]::IsPathRooted($Path)) { $Path } else { Join-Path $repoRoot $Path }
        $sizeMiB = Get-DirectorySizeMiB $target
        $tag = if ($Label) { $Label } else { $Path }
        Write-Host "[cache-audit] Size($tag): $sizeMiB MiB"
    }
}
