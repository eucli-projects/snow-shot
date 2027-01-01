import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import test from 'node:test';
import { fileURLToPath } from 'node:url';
import { verifyFastWindowVersionAndManifest } from '../fw-version.mjs';

const REPO_ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..', '..');

function seedTempRepo(overrides = {}) {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'snow-shot-fw-ver-'));
  fs.mkdirSync(path.join(dir, 'assets'), { recursive: true });
  fs.writeFileSync(path.join(dir, 'assets', 'icon.svg'), '<svg/>', 'utf8');
  fs.writeFileSync(
    path.join(dir, 'release.json'),
    JSON.stringify({ version: overrides.releaseVersion ?? '1.10.2' }),
    'utf8',
  );
  fs.writeFileSync(
    path.join(dir, 'CMakeLists.txt'),
    `project(snow_apps VERSION 0.2.0 LANGUAGES CXX)\nset(SNOW_SHOT_VERSION "${overrides.cmakeVersion ?? '1.10.2'}")\n`,
    'utf8',
  );
  fs.writeFileSync(
    path.join(dir, 'fw-app.json'),
    JSON.stringify({
      type: overrides.type ?? 'desktop-app',
      id: overrides.id ?? 'snow-shot',
      name: 'Snow Shot',
      description: 'Test',
      versionSource: overrides.versionSource ?? 'release.json',
      package: {
        windowsExecutable: overrides.windowsExecutable ?? 'bin/snow_shot.exe',
        icon: overrides.icon ?? 'assets/icon.svg',
      },
      commands: [],
    }),
    'utf8',
  );
  return dir;
}

test('accepts actual repository release.json, CMakeLists.txt, and fw-app.json', () => {
  const res = verifyFastWindowVersionAndManifest(REPO_ROOT);
  assert.equal(res.ok, true);
  assert.equal(res.id, 'snow-shot');
  assert.match(res.version, /^\d+\.\d+\.\d+$/);
});

test('rejects version drift between release.json and CMakeLists.txt', () => {
  const dir = seedTempRepo({ releaseVersion: '1.10.2', cmakeVersion: '1.10.3' });
  try {
    assert.throws(() => verifyFastWindowVersionAndManifest(dir), /版本号不一致/);
  } finally {
    fs.rmSync(dir, { recursive: true, force: true });
  }
});

test('rejects non-three-part version in release.json', () => {
  const dir = seedTempRepo({ releaseVersion: '1.10.2.1', cmakeVersion: '1.10.2.1' });
  try {
    assert.throws(() => verifyFastWindowVersionAndManifest(dir), /三段式 SemVer/);
  } finally {
    fs.rmSync(dir, { recursive: true, force: true });
  }
});

test('rejects missing icon file declared in fw-app.json', () => {
  const dir = seedTempRepo({ icon: 'assets/does-not-exist.svg' });
  try {
    assert.throws(() => verifyFastWindowVersionAndManifest(dir), /不存在或为空/);
  } finally {
    fs.rmSync(dir, { recursive: true, force: true });
  }
});
