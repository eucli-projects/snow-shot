import assert from 'node:assert/strict'
import { spawnSync } from 'node:child_process'
import fs from 'node:fs/promises'
import http from 'node:http'
import os from 'node:os'
import path from 'node:path'
import test from 'node:test'
import { fileURLToPath } from 'node:url'
import {
  APP_EXE_REL,
  APP_ID,
  DESKTOP_ID_BASE,
  ENV_DATA_DIR,
  ENV_INSTANCE,
  EXPECTED_COMMANDS,
  assertSentinelEmpty,
  copyAppDirClean,
  createSentinelEnv,
  pathExists,
} from './lib.mjs'
import {
  parseArgs,
  parseStdoutJsonLine,
  postControl,
  resolveAppDir,
  resolveDefaultStageDir,
  spawnTrackedApp,
} from './run.mjs'

const SCRIPT_DIR = path.dirname(fileURLToPath(import.meta.url))
const REPO_ROOT = path.resolve(SCRIPT_DIR, '..', '..', '..')
const RUN_PATH = path.join(SCRIPT_DIR, 'run.mjs')

test('exports snow-shot canonical constants', () => {
  assert.equal(APP_ID, 'snow-shot')
  assert.equal(APP_EXE_REL, path.join('bin', 'snow_shot.exe'))
  assert.equal(ENV_INSTANCE, 'SNOW_SHOT_INSTANCE')
  assert.equal(ENV_DATA_DIR, 'SNOW_SHOT_DATA_DIR')
  assert.equal(DESKTOP_ID_BASE, 'com.snowshot.app')
  assert.deepEqual([...EXPECTED_COMMANDS], ['open-main', 'open-settings'])
})

test('parseArgs defaults buildIfMissing to false and rejects missing or unknown flags', () => {
  const defaults = parseArgs([])
  assert.equal(defaults.help, false)
  assert.equal(defaults.appDir, '')
  assert.equal(defaults.buildIfMissing, false)

  const custom = parseArgs(['--app-dir', 'artifacts/snow-shot-stage', '--build-if-missing'])
  assert.equal(custom.appDir, 'artifacts/snow-shot-stage')
  assert.equal(custom.buildIfMissing, true)

  assert.equal(parseArgs(['--help']).help, true)
  assert.equal(parseArgs(['-h']).help, true)
  assert.throws(() => parseArgs(['--app-dir']), /缺少取值/)
  assert.throws(() => parseArgs(['--app-dir', '--help']), /缺少取值/)
  assert.throws(() => parseArgs(['--unknown-flag']), /未知参数/)
})

test('resolveDefaultStageDir reads version from release.json and resolveAppDir validates bin/snow_shot.exe', async t => {
  const stageDir = resolveDefaultStageDir(REPO_ROOT)
  const release = JSON.parse(await fs.readFile(path.join(REPO_ROOT, 'release.json'), 'utf8'))
  assert.equal(stageDir, path.join(REPO_ROOT, 'artifacts', `snow-shot-${release.version}-portable-stage`))

  const tmp = await fs.mkdtemp(path.join(os.tmpdir(), 'fw-snow-shot-resolve-'))
  t.after(() => fs.rm(tmp, { recursive: true, force: true }))
  await fs.writeFile(path.join(tmp, 'release.json'), '{"version":"9.8.7"}\n', 'utf8')
  assert.throws(() => resolveAppDir({ appDir: '', buildIfMissing: false }, tmp), /找不到已装配的/)

  const staged = path.join(tmp, 'custom-stage')
  await fs.mkdir(path.join(staged, 'bin'), { recursive: true })
  assert.throws(() => resolveAppDir({ appDir: staged, buildIfMissing: false }, tmp), /--app-dir 未包含/)
  await fs.writeFile(path.join(staged, 'bin', 'snow_shot.exe'), 'MOCK', 'utf8')
  assert.equal(resolveAppDir({ appDir: staged, buildIfMissing: false }, tmp), staged)
})

test('parseStdoutJsonLine extracts structured control frames and ignores non-JSON logs', () => {
  assert.equal(parseStdoutJsonLine('plain qt diagnostic line'), null)
  assert.equal(parseStdoutJsonLine('{broken-json'), null)
  const ready = parseStdoutJsonLine('{"type":"fw-app-control-ready","control":{"url":"http://127.0.0.1:9999"}}')
  assert.equal(ready.type, 'fw-app-control-ready')
  assert.equal(ready.control.url, 'http://127.0.0.1:9999')
})

test('postControl sends auth header, parses JSON, and rejects malformed non-JSON HTTP responses', async t => {
  let lastToken = null
  const server = http.createServer((req, res) => {
    lastToken = req.headers['x-fw-control-token'] ?? null
    const chunks = []
    req.on('data', c => chunks.push(c))
    req.on('end', () => {
      const parsed = JSON.parse(Buffer.concat(chunks).toString('utf8'))
      if (parsed.action === 'badJson') {
        res.writeHead(502, { 'Content-Type': 'text/plain' })
        res.end('<html>bad gateway</html>')
        return
      }
      res.writeHead(200, { 'Content-Type': 'application/json' })
      res.end(JSON.stringify({ ok: true, echo: parsed.action }))
    })
  })
  await new Promise(resolve => server.listen(0, '127.0.0.1', resolve))
  t.after(() => new Promise(resolve => server.close(resolve)))
  const { port } = server.address()
  const baseUrl = `http://127.0.0.1:${port}`

  const okRes = await postControl(baseUrl, 'secret-tok', { action: 'describeCapabilities' })
  assert.equal(okRes.status, 200)
  assert.equal(okRes.body.ok, true)
  assert.equal(lastToken, 'secret-tok')

  await postControl(baseUrl, null, { action: 'describeCapabilities' })
  assert.equal(lastToken, null)

  await assert.rejects(() => postControl(baseUrl, 'tok', { action: 'badJson' }), /非合法 JSON/)
})

test('spawnTrackedApp flushes trailing stderr and stdout events before waitExit resolves', async () => {
  const activePids = new Set()
  const proc = spawnTrackedApp(
    process.execPath,
    [
      '-e',
      'process.stdout.write(JSON.stringify({type:"fw-app-control-ready",control:{url:"http://127.0.0.1:1"}})+"\\n"); process.stderr.write("启动配置非法: trailing-flush-check\\n"); process.exit(2);',
    ],
    { cwd: SCRIPT_DIR, env: process.env, activePids },
  )
  const evt = await proc.waitForEvent(e => e?.type === 'fw-app-control-ready', 'mock-ready')
  assert.equal(evt.control.url, 'http://127.0.0.1:1')
  const code = await proc.waitExit()
  assert.equal(code, 2)
  assert.match(proc.stderrText(), /trailing-flush-check/)
  assert.equal(activePids.size, 0)
})

test('copyAppDirClean preserves bin/snow_shot.exe and skips runtime state files', async t => {
  const tmp = await fs.mkdtemp(path.join(os.tmpdir(), 'fw-snow-shot-copy-'))
  t.after(() => fs.rm(tmp, { recursive: true, force: true }))
  const src = path.join(tmp, 'src')
  const dst = path.join(tmp, 'dst')

  await fs.mkdir(path.join(src, 'bin'), { recursive: true })
  await fs.mkdir(path.join(src, 'user-data'), { recursive: true })
  await fs.writeFile(path.join(src, 'bin', 'snow_shot.exe'), 'EXE', 'utf8')
  await fs.writeFile(path.join(src, 'user-data', 'dirty.json'), '{}', 'utf8')
  await fs.writeFile(path.join(src, 'launch.local.json'), '{}', 'utf8')
  await fs.writeFile(path.join(src, 'window-bounds.json'), '{}', 'utf8')
  await fs.writeFile(path.join(src, 'single-instance.json'), '{}', 'utf8')

  await copyAppDirClean(src, dst)
  assert.equal(await pathExists(path.join(dst, 'bin', 'snow_shot.exe')), true)
  assert.equal(await pathExists(path.join(dst, 'user-data')), false)
  assert.equal(await pathExists(path.join(dst, 'launch.local.json')), false)
  assert.equal(await pathExists(path.join(dst, 'window-bounds.json')), false)
  assert.equal(await pathExists(path.join(dst, 'single-instance.json')), false)
})

test('createSentinelEnv isolates env overrides and assertSentinelEmpty detects stray writes', async t => {
  const tmp = await fs.mkdtemp(path.join(os.tmpdir(), 'fw-snow-shot-sentinel-'))
  t.after(() => fs.rm(tmp, { recursive: true, force: true }))

  const prevInst = process.env[ENV_INSTANCE]
  process.env[ENV_INSTANCE] = 'leaked-parent-instance'
  t.after(() => {
    if (prevInst === undefined) delete process.env[ENV_INSTANCE]
    else process.env[ENV_INSTANCE] = prevInst
  })

  const sentinel = await createSentinelEnv(tmp, 'unit')
  assert.equal(sentinel.env[ENV_INSTANCE], undefined)
  await assertSentinelEmpty(sentinel.dirs, 'clean')

  await fs.writeFile(path.join(sentinel.dirs.APPDATA, 'stray.txt'), 'boom', 'utf8')
  await assert.rejects(() => assertSentinelEmpty(sentinel.dirs, 'dirty'), /越界写入哨兵目录 APPDATA/)
  await assertSentinelEmpty(sentinel.dirs, 'ignored', { ignoreKeys: ['APPDATA'] })
})

test('--help exits cleanly with snow-shot usage text', () => {
  const res = spawnSync(process.execPath, [RUN_PATH, '--help'], { encoding: 'utf8' })
  assert.equal(res.status, 0)
  assert.match(res.stdout, /verify-app-isolation/)
  assert.match(res.stdout, /--app-dir/)
  assert.match(res.stdout, /bin\/snow_shot\.exe/)
})
