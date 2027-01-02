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

const RESERVED_PACKAGE_DIRS = new Set(['data', 'webview2', 'package']);
const SAFE_ID_RE = /^[A-Za-z0-9_-]+$/;
const SAFE_COMMAND_RE = /^[A-Za-z0-9_.-]+$/;
const EXPECTED_BUILD_TARGETS = [
  'bin/snow_shot.exe',
  'bin/snow-shot-mcp.exe',
  'bin/crashpad_handler.exe',
  'bin/snow-shot-updater.exe',
  'bin/__data_directory',
  'bin/assets',
  'bin/audios',
  'share/snow-shot/licenses',
  'snow-shot-installation.json',
];

function assertSafeRelPath(raw, field) {
  assert.equal(typeof raw, 'string', `${field} must be a string`);
  const rel = raw.trim().replaceAll('\\', '/');
  assert.ok(rel.length > 0, `${field} must not be empty`);
  assert.equal(path.isAbsolute(rel), false, `${field} must be relative: ${rel}`);
  const parts = rel.split('/');
  assert.equal(
    parts.some((p) => !p || p === '.' || p === '..'),
    false,
    `${field} contains unsafe path segment: ${rel}`,
  );
  return rel;
}

function validateFwAppCommands(commands) {
  assert.ok(Array.isArray(commands), 'fw-app.json commands must be an array');
  const seen = new Set();
  for (let i = 0; i < commands.length; i += 1) {
    const cmd = commands[i];
    assert.ok(cmd && typeof cmd === 'object' && !Array.isArray(cmd), `commands[${i}] must be an object`);
    assert.deepEqual(Object.keys(cmd).sort(), ['id', 'title'], `commands[${i}] must only declare id and title`);
    assert.match(String(cmd.id ?? ''), SAFE_ID_RE, `commands[${i}].id must be a safe identifier`);
    assert.equal(seen.has(cmd.id), false, `commands[${i}].id is duplicated: ${cmd.id}`);
    seen.add(cmd.id);
    const title = typeof cmd.title === 'string' ? cmd.title.trim() : '';
    assert.ok(title.length > 0 && [...title].length <= 80, `commands[${i}].title must be 1..80 chars`);
  }
}

function validateFwBuildRecipe(buildConfig, manifest) {
  assert.ok(buildConfig && typeof buildConfig === 'object' && !Array.isArray(buildConfig));
  assert.deepEqual(Object.keys(buildConfig), ['profiles'], 'fw-app.build.json top-level must only contain profiles');
  const { profiles } = buildConfig;
  assert.ok(profiles && typeof profiles === 'object' && !Array.isArray(profiles));
  assert.deepEqual(Object.keys(profiles).sort(), ['dev', 'release'], 'profiles must declare exactly release and dev');

  const winExe = manifest.package.windowsExecutable;
  for (const profileId of ['release', 'dev']) {
    const profile = profiles[profileId];
    assert.deepEqual(
      Object.keys(profile).sort(),
      ['build', 'files', 'stageDir'],
      `profiles.${profileId} must only contain build, stageDir, files`,
    );
    assert.deepEqual(
      Object.keys(profile.build).sort(),
      ['args', 'command'],
      `profiles.${profileId}.build must only contain command and args`,
    );
    assert.match(profile.build.command, SAFE_COMMAND_RE, `profiles.${profileId}.build.command must be a bare executable name`);
    assert.ok(
      Array.isArray(profile.build.args) && profile.build.args.length > 0,
      `profiles.${profileId}.build.args must be a non-empty array`,
    );
    for (const arg of profile.build.args) {
      assert.equal(typeof arg, 'string');
      assert.ok(arg.trim().length > 0 && arg.trim().length <= 240);
    }

    const stageDir = assertSafeRelPath(profile.stageDir, `profiles.${profileId}.stageDir`);
    const stageLeaf = stageDir.split('/').at(-1).toLowerCase();
    assert.equal(RESERVED_PACKAGE_DIRS.has(stageLeaf), false, `stageDir must not end in reserved name: ${stageDir}`);

    const mirrorFlagIdx = profile.build.args.indexOf('-MirrorStageDir');
    assert.ok(
      mirrorFlagIdx >= 0 && mirrorFlagIdx + 1 < profile.build.args.length,
      `profiles.${profileId}.build.args must pass -MirrorStageDir <dir>`,
    );
    const mirrorRoot = assertSafeRelPath(
      profile.build.args[mirrorFlagIdx + 1],
      `profiles.${profileId}.build.args[-MirrorStageDir]`,
    );

    assert.ok(Array.isArray(profile.files) && profile.files.length > 0, `profiles.${profileId}.files must be non-empty`);
    const seenTo = new Set();
    for (let i = 0; i < profile.files.length; i += 1) {
      const entry = profile.files[i];
      assert.deepEqual(Object.keys(entry).sort(), ['from', 'to']);
      const from = assertSafeRelPath(entry.from, `profiles.${profileId}.files[${i}].from`);
      const to = assertSafeRelPath(entry.to, `profiles.${profileId}.files[${i}].to`);
      assert.equal(from, `${mirrorRoot}/${to}`, `profiles.${profileId}.files[${i}].from must mirror ${mirrorRoot}/${to}`);
      assert.notEqual(to.toLowerCase(), 'fw-app.json', 'files must not overwrite fw-app.json');
      const topDir = to.split('/')[0].toLowerCase();
      assert.equal(RESERVED_PACKAGE_DIRS.has(topDir), false, `files.to must not target reserved top-level dir: ${to}`);
      assert.equal(seenTo.has(to.toLowerCase()), false, `duplicate files.to target: ${to}`);
      seenTo.add(to.toLowerCase());
    }
    assert.ok(seenTo.has(winExe.toLowerCase()), `profiles.${profileId}.files must include windowsExecutable ${winExe}`);
    assert.deepEqual(
      [...seenTo].sort(),
      EXPECTED_BUILD_TARGETS.map((target) => target.toLowerCase()).sort(),
      `profiles.${profileId}.files must exactly match the audited portable stage layout`,
    );
  }
}

test('fw-app.build.json and fw-app.json commands satisfy FastWindow v5 schema', () => {
  const manifest = JSON.parse(fs.readFileSync(path.join(REPO_ROOT, 'fw-app.json'), 'utf8'));
  const buildConfig = JSON.parse(fs.readFileSync(path.join(REPO_ROOT, 'fw-app.build.json'), 'utf8'));

  validateFwAppCommands(manifest.commands ?? []);
  assert.deepEqual(
    (manifest.commands ?? []).map((c) => c.id),
    ['open-main', 'open-settings'],
    'fw-app.json must declare open-main and open-settings host commands',
  );
  validateFwBuildRecipe(buildConfig, manifest);

  // Negative checks ensure schema validator rejects malformed recipes and command declarations.
  assert.throws(() => validateFwAppCommands([{ id: 'bad id!', title: 'Invalid' }]));
  assert.throws(() => validateFwAppCommands([{ id: 'dup', title: 'A' }, { id: 'dup', title: 'B' }]));
  assert.throws(() => validateFwBuildRecipe({ ...buildConfig, extra: true }, manifest));
  const badCmd = structuredClone(buildConfig);
  badCmd.profiles.release.build.command = 'pwsh -c evil';
  assert.throws(() => validateFwBuildRecipe(badCmd, manifest));
  const badReserved = structuredClone(buildConfig);
  badReserved.profiles.release.files.push({ from: 'artifacts/x', to: 'data/leak' });
  assert.throws(() => validateFwBuildRecipe(badReserved, manifest));
});

test('package-fw-app.ps1 -MirrorStageDir resets and mirrors all fw-app.build.json portable entries', { skip: !hasPwsh() }, () => {
  const { base, stage, out } = createMockPortableStage();
  const mirror = path.join(base, 'mirror');
  try {
    fs.writeFileSync(path.join(stage, 'bin', 'snow-shot-mcp.exe'), 'MOCK-MCP', 'utf8');
    fs.writeFileSync(path.join(stage, 'bin', 'crashpad_handler.exe'), 'MOCK-CRASHPAD', 'utf8');
    fs.writeFileSync(path.join(stage, 'bin', 'snow-shot-updater.exe'), 'MOCK-UPDATER', 'utf8');
    fs.mkdirSync(path.join(stage, 'bin', 'assets', 'ocr', 'runtimes', '1.0', 'windows-x64'), { recursive: true });
    fs.writeFileSync(path.join(stage, 'bin', 'assets', 'ocr', 'asset-manifest.json'), '{}', 'utf8');
    fs.writeFileSync(
      path.join(stage, 'bin', 'assets', 'ocr', 'runtimes', '1.0', 'windows-x64', '.complete.json'),
      '{"schema":1}',
      'utf8',
    );
    fs.mkdirSync(path.join(stage, 'bin', 'audios'), { recursive: true });
    fs.writeFileSync(path.join(stage, 'bin', 'audios', 'camera_shutter.mp3'), 'MOCK-AUDIO', 'utf8');
    fs.writeFileSync(path.join(stage, 'snow-shot-installation.json'), '{"variant":"portable"}', 'utf8');

    fs.mkdirSync(mirror, { recursive: true });
    fs.writeFileSync(path.join(mirror, 'stale-leftover.txt'), 'must-be-removed', 'utf8');

    execFileSync(
      'pwsh',
      ['-NoProfile', '-File', PACKAGER, '-StageDir', stage, '-OutDir', out, '-MirrorStageDir', mirror],
      { cwd: REPO_ROOT, encoding: 'utf8' },
    );

    assert.equal(fs.existsSync(path.join(mirror, 'stale-leftover.txt')), false, 'mirror must reset stale files');
    const buildConfig = JSON.parse(fs.readFileSync(path.join(REPO_ROOT, 'fw-app.build.json'), 'utf8'));
    const releaseMirrorPrefix = 'artifacts/fw-portable-stage/';
    for (const entry of buildConfig.profiles.release.files) {
      assert.ok(entry.from.startsWith(releaseMirrorPrefix), `unexpected from prefix: ${entry.from}`);
      const rel = entry.from.slice(releaseMirrorPrefix.length);
      assert.equal(
        fs.existsSync(path.join(mirror, ...rel.split('/'))),
        true,
        `mirrored stage must contain fw-app.build.json source: ${rel}`,
      );
    }
    assert.equal(
      fs.existsSync(path.join(mirror, 'bin', 'assets', 'ocr', 'runtimes', '1.0', 'windows-x64', '.complete.json')),
      true,
      'mirrored stage must preserve nested OCR completion markers',
    );
  } finally {
    fs.rmSync(base, { recursive: true, force: true });
  }
});

test('cloud workflows gate portable builds with verify-app-isolation, resilient L4 cache, and matching dry-run permissions', () => {
  const cacheWf = fs.readFileSync(path.join(REPO_ROOT, '.github', 'workflows', 'build-windows-cache.yml'), 'utf8');
  const releaseWf = fs.readFileSync(path.join(REPO_ROOT, '.github', 'workflows', 'release.yml'), 'utf8');

  const isoInvocation = 'verify-app-isolation/run.mjs --app-dir "artifacts/snow-shot-$ver-portable-stage"';
  for (const [name, content] of [
    ['build-windows-cache.yml', cacheWf],
    ['release.yml', releaseWf],
  ]) {
    const isoIdx = content.indexOf(isoInvocation);
    const uploadIdx = content.indexOf('actions/upload-artifact@');
    assert.ok(isoIdx > 0, `${name} must run verify-app-isolation against the staged portable directory`);
    assert.ok(uploadIdx > isoIdx, `${name} must run verify-app-isolation before uploading fw-app-raw`);
    assert.match(
      content,
      /Save L4 OCR & QR assets cache[\s\S]*?if:.*\(success\(\) \|\| failure\(\)\).*steps\.setup\.outputs\.ocr-cache-hit != 'true' && steps\.setup\.outputs\.ocr-cache-key != ''/,
      `${name} L4 OCR/QR cache save must survive late verification failures`,
    );
  }

  const dryRunBlock = cacheWf.slice(cacheWf.indexOf('verify-store-dry-run:'));
  assert.match(
    dryRunBlock,
    /permissions:\s*\r?\n\s+contents:\s*write/,
    'verify-store-dry-run must declare contents: write to satisfy callee release-fw-app.yml without startup_failure',
  );
  assert.match(dryRunBlock, /dry_run:\s*true/, 'verify-store-dry-run must keep dry_run: true');
});
