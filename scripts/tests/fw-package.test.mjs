import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import test from 'node:test';
import { fileURLToPath } from 'node:url';

const REPO_ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..', '..');
const PACKAGER = path.join(REPO_ROOT, 'scripts', 'package-fw-app.ps1');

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
