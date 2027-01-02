import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import test from 'node:test';
import { fileURLToPath } from 'node:url';

const REPO_ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..', '..');
const PACKAGER = path.join(REPO_ROOT, 'scripts', 'package-fw-app.ps1');
const CACHE_HELPER = path.join(REPO_ROOT, 'scripts', 'ci-windows-cache-helper.ps1');

function hasPwsh() {
  try {
    execFileSync('pwsh', ['--version'], { stdio: 'ignore' });
    return true;
  } catch {
    return false;
  }
}

function createMockPortableStage() {
  const base = fs.mkdtempSync(path.join(os.tmpdir(), 'snow-shot-fw-pkg-'));
  const stage = path.join(base, 'stage');
  const out = path.join(base, 'out');
  fs.mkdirSync(path.join(stage, 'bin'), { recursive: true });
  fs.mkdirSync(path.join(stage, 'share', 'snow-shot', 'licenses'), { recursive: true });
  fs.writeFileSync(path.join(stage, 'bin', 'snow_shot.exe'), 'MOCK-PE', 'utf8');
  fs.writeFileSync(path.join(stage, 'bin', '__data_directory'), 'portable', 'utf8');
  fs.writeFileSync(path.join(stage, 'share', 'snow-shot', 'licenses', 'LICENSES.txt'), 'GPL-3.0', 'utf8');
  return { base, stage, out };
}

test('packs valid portable stage deterministically into FastWindow raw ZIP', { skip: !hasPwsh() }, () => {
  const { base, stage, out } = createMockPortableStage();
  try {
    const runPack = (targetOut) => {
      const raw = execFileSync(
        'pwsh',
        ['-NoProfile', '-File', PACKAGER, '-StageDir', stage, '-OutDir', targetOut],
        { cwd: REPO_ROOT, encoding: 'utf8' },
      );
      const lastLine = raw.trim().split(/\r?\n/).pop();
      return JSON.parse(lastLine);
    };

    const first = runPack(path.join(out, 'run1'));
    const second = runPack(path.join(out, 'run2'));

    assert.equal(first.appId, 'snow-shot');
    assert.equal(first.zipName, `snow-shot-${first.version}-windows-x64.zip`);
    assert.equal(fs.existsSync(first.zipPath), true);
    assert.equal(first.sha256, second.sha256, 'deterministic ZIP must produce identical SHA-256');
    assert.ok(first.sizeBytes > 0);
  } finally {
    fs.rmSync(base, { recursive: true, force: true });
  }
});

test('rejects stage containing reserved top-level data directory', { skip: !hasPwsh() }, () => {
  const { base, stage, out } = createMockPortableStage();
  try {
    fs.mkdirSync(path.join(stage, 'data'), { recursive: true });
    assert.throws(() => {
      execFileSync(
        'pwsh',
        ['-NoProfile', '-File', PACKAGER, '-StageDir', stage, '-OutDir', out],
        { cwd: REPO_ROOT, encoding: 'utf8', stdio: 'pipe' },
      );
    });
  } finally {
    fs.rmSync(base, { recursive: true, force: true });
  }
});

test('rejects stage missing required executable or license notice', { skip: !hasPwsh() }, () => {
  const { base, stage, out } = createMockPortableStage();
  try {
    fs.rmSync(path.join(stage, 'share', 'snow-shot', 'licenses', 'LICENSES.txt'));
    assert.throws(() => {
      execFileSync(
        'pwsh',
        ['-NoProfile', '-File', PACKAGER, '-StageDir', stage, '-OutDir', out],
        { cwd: REPO_ROOT, encoding: 'utf8', stdio: 'pipe' },
      );
    });
  } finally {
    fs.rmSync(base, { recursive: true, force: true });
  }
});

test('cache helper handles empty directories safely under StrictMode', { skip: !hasPwsh() }, () => {
  const emptyDir = fs.mkdtempSync(path.join(os.tmpdir(), 'snow-shot-empty-dir-'));
  try {
    const out = execFileSync(
      'pwsh',
      ['-NoProfile', '-File', CACHE_HELPER, '-Action', 'report-dir-size', '-Path', emptyDir, '-Label', 'empty-check'],
      { cwd: REPO_ROOT, encoding: 'utf8' },
    );
    assert.match(out, /Size\(empty-check\): 0 MiB/);
  } finally {
    fs.rmSync(emptyDir, { recursive: true, force: true });
  }
});

test('cache helper restores deterministic git commit mtimes per file', { skip: !hasPwsh() }, () => {
  const repoDir = fs.mkdtempSync(path.join(os.tmpdir(), 'snow-shot-git-mtime-'));
  try {
    const git = (args, extraEnv = {}) => execFileSync('git', ['-C', repoDir, ...args], {
      encoding: 'utf8',
      env: {
        ...process.env,
        GIT_AUTHOR_NAME: 'Test',
        GIT_AUTHOR_EMAIL: 'test@example.com',
        GIT_COMMITTER_NAME: 'Test',
        GIT_COMMITTER_EMAIL: 'test@example.com',
        ...extraEnv,
      },
    });
    git(['init']);
    fs.writeFileSync(path.join(repoDir, 'old.txt'), 'v1\n', 'utf8');
    git(['add', 'old.txt']);
    git(['commit', '-m', 'c1'], {
      GIT_AUTHOR_DATE: '1700000000 +0000',
      GIT_COMMITTER_DATE: '1700000000 +0000',
    });
    fs.writeFileSync(path.join(repoDir, 'new.txt'), 'v2\n', 'utf8');
    git(['add', 'new.txt']);
    git(['commit', '-m', 'c2'], {
      GIT_AUTHOR_DATE: '1700003600 +0000',
      GIT_COMMITTER_DATE: '1700003600 +0000',
    });
    // Simulate fresh checkout resetting both files to current wall-clock time.
    const now = new Date();
    fs.utimesSync(path.join(repoDir, 'old.txt'), now, now);
    fs.utimesSync(path.join(repoDir, 'new.txt'), now, now);

    execFileSync(
      'pwsh',
      ['-NoProfile', '-File', CACHE_HELPER, '-Action', 'restore-git-mtimes', '-Path', repoDir],
      { cwd: REPO_ROOT, encoding: 'utf8' },
    );
    const oldSec = Math.round(fs.statSync(path.join(repoDir, 'old.txt')).mtimeMs / 1000);
    const newSec = Math.round(fs.statSync(path.join(repoDir, 'new.txt')).mtimeMs / 1000);
    assert.equal(oldSec, 1700000000, 'untouched file must restore to its earlier commit timestamp');
    assert.equal(newSec, 1700003600, 'edited file must restore to its newer commit timestamp');
  } finally {
    fs.rmSync(repoDir, { recursive: true, force: true });
  }
});

test('fast no-LTCG overlay triplet avoids vcpkg env-stripping and /GL bitcode', () => {
  const fastTripletRaw = fs.readFileSync(
    path.join(REPO_ROOT, 'cmake', 'vcpkg-overlay-triplets-fast', 'x64-windows-static.cmake'),
    'utf8',
  );
  const fastTriplet = fastTripletRaw
    .split(/\r?\n/)
    .filter((line) => !line.trimStart().startsWith('#'))
    .join('\n');
  assert.match(fastTriplet, /\/O2 \/GL- \/Gw \/Gy/, 'fast triplet must emit native /O2 /GL- objects');
  assert.match(fastTriplet, /\/OPT:REF \/OPT:ICF/, 'fast triplet must preserve /OPT:REF /OPT:ICF');
  assert.doesNotMatch(fastTriplet, /\/GL(?:\s|")/, 'fast triplet must never enable /GL');
  assert.doesNotMatch(fastTriplet, /\/LTCG/, 'fast triplet must never enable /LTCG');
  assert.doesNotMatch(fastTriplet, /\$ENV\{/, 'fast triplet must not read stripped env vars');

  const bootstrap = fs.readFileSync(path.join(REPO_ROOT, 'scripts', 'bootstrap.ps1'), 'utf8');
  const fastIdx = bootstrap.indexOf('cmake/vcpkg-overlay-triplets-fast');
  const baseIdx = bootstrap.indexOf('cmake/vcpkg-overlay-triplets\'');
  assert.ok(fastIdx > 0 && baseIdx > fastIdx, 'bootstrap must prepend fast overlay triplets before base overlay');

  const warnings = fs.readFileSync(path.join(REPO_ROOT, 'cmake', 'ProjectWarnings.cmake'), 'utf8');
  assert.match(warnings, /SNOW_APPS_DISABLE_LTCG/, 'ProjectWarnings must expose SNOW_APPS_DISABLE_LTCG native-codegen hook');

  const fwPackager = fs.readFileSync(PACKAGER, 'utf8');
  assert.match(
    fwPackager,
    /VCPKG_OVERLAY_TRIPLETS:STRING=\$expectedOverlayTriplets/,
    'package-fw-app.ps1 must forward fast overlay triplets to CMake so vcpkg manifest mode never overwrites fast static libs',
  );

  const cacheHelper = fs.readFileSync(CACHE_HELPER, 'utf8');
  assert.match(
    cacheHelper,
    /cargoBuildRoot/,
    'prune-build-for-cache must preserve cargo/**/*.pdb so Cargo does not falsely recompile snow-ocr-process on warm runs',
  );
});
