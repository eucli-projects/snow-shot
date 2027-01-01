import fs from 'node:fs';
import path from 'node:path';
import process from 'node:process';
import { fileURLToPath } from 'node:url';

const SEMVER_THREE_PART_RE = /^(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)$/;
const CMAKE_VERSION_RE = /set\(\s*SNOW_SHOT_VERSION\s+"([^"]+)"\s*\)/;

export function verifyFastWindowVersionAndManifest(repoRoot) {
  const root = path.resolve(repoRoot);
  const releasePath = path.join(root, 'release.json');
  const cmakePath = path.join(root, 'CMakeLists.txt');
  const manifestPath = path.join(root, 'fw-app.json');

  const releaseJson = JSON.parse(fs.readFileSync(releasePath, 'utf8'));
  const releaseVersion = typeof releaseJson?.version === 'string' ? releaseJson.version.trim() : '';
  if (!SEMVER_THREE_PART_RE.test(releaseVersion)) {
    throw new Error(`release.json version 必须为严格三段式 SemVer，当前为: ${releaseVersion || '(empty)'}`);
  }

  const cmakeText = fs.readFileSync(cmakePath, 'utf8');
  const cmakeMatch = cmakeText.match(CMAKE_VERSION_RE);
  if (!cmakeMatch) {
    throw new Error('CMakeLists.txt 缺少 set(SNOW_SHOT_VERSION "...") 声明');
  }
  const cmakeVersion = cmakeMatch[1].trim();
  if (cmakeVersion !== releaseVersion) {
    throw new Error(
      `版本号不一致：release.json=${releaseVersion}，CMakeLists.txt(SNOW_SHOT_VERSION)=${cmakeVersion}`,
    );
  }

  const manifest = JSON.parse(fs.readFileSync(manifestPath, 'utf8'));
  if (manifest?.type !== 'desktop-app') {
    throw new Error(`fw-app.json type 必须为 desktop-app，当前为: ${manifest?.type || '(empty)'}`);
  }
  if (manifest?.id !== 'snow-shot') {
    throw new Error(`fw-app.json id 必须为 snow-shot，当前为: ${manifest?.id || '(empty)'}`);
  }
  if (manifest?.versionSource !== 'release.json') {
    throw new Error(`fw-app.json versionSource 必须指向 release.json，当前为: ${manifest?.versionSource || '(empty)'}`);
  }
  const exe = typeof manifest?.package?.windowsExecutable === 'string' ? manifest.package.windowsExecutable.trim() : '';
  if (!exe.toLowerCase().endsWith('.exe')) {
    throw new Error(`fw-app.json package.windowsExecutable 必须指向 .exe，当前为: ${exe || '(empty)'}`);
  }
  const iconRel = typeof manifest?.package?.icon === 'string' ? manifest.package.icon.trim() : '';
  if (!iconRel || (!iconRel.toLowerCase().endsWith('.svg') && !iconRel.toLowerCase().endsWith('.png'))) {
    throw new Error(`fw-app.json package.icon 必须指向 .svg 或 .png，当前为: ${iconRel || '(empty)'}`);
  }
  const iconFull = path.join(root, ...iconRel.split('/'));
  if (!fs.existsSync(iconFull) || !fs.statSync(iconFull).isFile() || fs.statSync(iconFull).size === 0) {
    throw new Error(`fw-app.json package.icon 指向的文件不存在或为空: ${iconRel}`);
  }

  return {
    ok: true,
    id: manifest.id,
    version: releaseVersion,
    versionSource: manifest.versionSource,
    windowsExecutable: exe,
    icon: iconRel,
  };
}

function main() {
  const args = process.argv.slice(2);
  let root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
  let check = false;

  for (let i = 0; i < args.length; i += 1) {
    const arg = args[i];
    if (arg === '--check') {
      check = true;
      continue;
    }
    if (arg === '--root' && i + 1 < args.length) {
      root = path.resolve(args[i + 1]);
      i += 1;
      continue;
    }
    if (arg === '-h' || arg === '--help') {
      console.log('用法: node scripts/fw-version.mjs --check [--root <仓库根目录>]');
      return;
    }
    throw new Error(`不支持的参数: ${arg}`);
  }

  if (!check) {
    throw new Error('请显式指定 --check 执行版本号与 FastWindow 清单一致性校验');
  }
  const result = verifyFastWindowVersionAndManifest(root);
  console.log(JSON.stringify(result));
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  try {
    main();
  } catch (err) {
    process.stderr.write(`[fw-version] FAIL: ${err?.message || err}\n`);
    process.exitCode = 1;
  }
}
