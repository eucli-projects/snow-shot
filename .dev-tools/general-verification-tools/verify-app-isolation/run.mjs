#!/usr/bin/env node
import assert from 'node:assert/strict'
import fs from 'node:fs/promises'
import os from 'node:os'
import path from 'node:path'
import process from 'node:process'
import { fileURLToPath, pathToFileURL } from 'node:url'
import {
  APP_EXE_REL,
  APP_ID,
  BOUNDS_EVENT_WAIT_MS,
  DESKTOP_ID_BASE,
  ENV_DATA_DIR,
  ENV_INSTANCE,
  EXPECTED_COMMANDS,
  HELP_TEXT,
  INVALID_EXIT_WAIT_MS,
  IS_WINDOWS,
  SHUTDOWN_EXIT_WAIT_MS,
  assertSentinelEmpty,
  copyAppDirClean,
  createSentinelEnv,
  killProcessTree,
  log,
  parseArgs,
  parseStdoutJsonLine,
  pathExists,
  postControl,
  resolveAppDir,
  resolveDefaultStageDir,
  spawnTrackedApp,
} from './lib.mjs'

export {
  APP_EXE_REL,
  APP_ID,
  DESKTOP_ID_BASE,
  ENV_DATA_DIR,
  ENV_INSTANCE,
  EXPECTED_COMMANDS,
  parseArgs,
  parseStdoutJsonLine,
  postControl,
  resolveAppDir,
  resolveDefaultStageDir,
  spawnTrackedApp,
}

const SCRIPT_DIR = path.dirname(fileURLToPath(import.meta.url))
const REPO_ROOT = path.resolve(SCRIPT_DIR, '..', '..', '..')

async function verifyInvalidOverrides(sourceAppDir, workDir, activePids) {
  const appCopy = path.join(workDir, 'app-invalid')
  await copyAppDirClean(sourceAppDir, appCopy)
  const exePath = path.join(appCopy, APP_EXE_REL)
  const sentinel = await createSentinelEnv(workDir, 'invalid')

  const cases = [
    { label: 'invalid-cli-data-dir', args: ['--data-dir', 'relative/path'], env: sentinel.env },
    { label: 'invalid-cli-instance', args: ['--instance', '../escape'], env: sentinel.env },
    { label: 'invalid-env-data-dir', args: [], env: { ...sentinel.env, [ENV_DATA_DIR]: 'relative/env-path' } },
    { label: 'invalid-env-instance', args: [], env: { ...sentinel.env, [ENV_INSTANCE]: '../bad-env' } },
  ]

  for (const tc of cases) {
    const proc = spawnTrackedApp(exePath, tc.args, { cwd: appCopy, env: tc.env, activePids })
    const code = await proc.waitExit(INVALID_EXIT_WAIT_MS)
    assert.equal(code, 2, `${tc.label} 必须快速失败退出码 2，实际=${code}`)
    assert.match(proc.stderrText(), /启动配置非法/, `${tc.label} stderr 缺少非法配置诊断: ${proc.stderrText()}`)
    assert.equal(await pathExists(path.join(appCopy, 'user-data')), false, `${tc.label} 拒绝启动前不得创建默认 user-data/`)
  }

  for (const [label, payload] of [
    ['unknown-key launch.local.json', '{"unknownField": 1}\n'],
    ['corrupt launch.local.json', '{broken-json\n'],
  ]) {
    await fs.writeFile(path.join(appCopy, 'launch.local.json'), payload, 'utf8')
    const badFileProc = spawnTrackedApp(exePath, [], { cwd: appCopy, env: sentinel.env, activePids })
    const badFileCode = await badFileProc.waitExit(INVALID_EXIT_WAIT_MS)
    assert.equal(badFileCode, 2, `${label} 必须快速失败退出码 2，实际=${badFileCode}`)
    assert.match(badFileProc.stderrText(), /启动配置非法/, `${label} 诊断缺失: ${badFileProc.stderrText()}`)
    assert.equal(await pathExists(path.join(appCopy, 'user-data')), false, `${label} 不得创建默认 user-data/`)
  }
  await assertSentinelEmpty(sentinel.dirs, 'invalid-overrides')
  log('PASS invalid-overrides | CLI/Env/launch.local.json fast-fail & zero pollution')
}

async function verifyDualInstancesAndForwarding(sourceAppDir, workDir, activePids) {
  const appCopyA = path.join(workDir, 'app-alpha')
  const appCopyB = path.join(workDir, 'app-beta')
  await copyAppDirClean(sourceAppDir, appCopyA)
  await copyAppDirClean(sourceAppDir, appCopyB)

  const dirA = path.join(workDir, 'iso-alpha')
  const dirB = path.join(workDir, 'iso-beta')
  await fs.mkdir(path.join(dirA, 'user-data'), { recursive: true })
  await fs.writeFile(
    path.join(dirA, 'user-data', 'portable-marker.json'),
    `${JSON.stringify({ persisted: 'keep-me' }, null, 2)}\n`,
    'utf8',
  )
  const sentinelA = await createSentinelEnv(workDir, 'alpha')
  const sentinelB = await createSentinelEnv(workDir, 'beta')

  const procA = spawnTrackedApp(
    path.join(appCopyA, APP_EXE_REL),
    ['--fw-launched', '--fw-action', 'hide', '--fw-mode', 'default', '--fw-command', 'open-settings', '--instance', 'iso-alpha', '--data-dir', dirA],
    { cwd: appCopyA, env: sentinelA.env, activePids },
  )
  const procB = spawnTrackedApp(
    path.join(appCopyB, APP_EXE_REL),
    ['--fw-launched', '--fw-action', 'hide', '--fw-mode', 'default', '--instance', 'iso-beta', '--data-dir', dirB],
    { cwd: appCopyB, env: sentinelB.env, activePids },
  )

  const [readyEvtA, readyEvtB, cmdsEvtA, cmdsEvtB] = await Promise.all([
    procA.waitForEvent(e => e?.type === 'fw-app-control-ready' && e.control?.url, 'alpha control-ready'),
    procB.waitForEvent(e => e?.type === 'fw-app-control-ready' && e.control?.url, 'beta control-ready'),
    procA.waitForEvent(e => e?.type === 'fw-app-commands' && Array.isArray(e.commands), 'alpha fw-app-commands'),
    procB.waitForEvent(e => e?.type === 'fw-app-commands' && Array.isArray(e.commands), 'beta fw-app-commands'),
  ])
  const ctrlA = readyEvtA.control
  const ctrlB = readyEvtB.control

  assert.ok(
    procA.events.indexOf(readyEvtA) < procA.events.indexOf(cmdsEvtA),
    'alpha: fw-app-control-ready 必须严格先于 fw-app-commands',
  )
  assert.ok(
    procB.events.indexOf(readyEvtB) < procB.events.indexOf(cmdsEvtB),
    'beta: fw-app-control-ready 必须严格先于 fw-app-commands',
  )
  assert.equal(ctrlA.appId, APP_ID)
  assert.equal(ctrlA.serverId, 'fw-control')
  assert.equal(ctrlA.protocolVersion, 1)
  assert.equal(ctrlB.appId, APP_ID)
  assert.notEqual(ctrlA.url, ctrlB.url, '双实例控制服务端口不可碰撞')
  assert.notEqual(ctrlA.token, ctrlB.token, '双实例控制令牌不可碰撞')
  assert.deepEqual(cmdsEvtA.commands.map(c => c.id), [...EXPECTED_COMMANDS])
  assert.deepEqual(cmdsEvtB.commands.map(c => c.id), [...EXPECTED_COMMANDS])

  // Auth, protocol & host shortcut checks.
  assert.equal((await postControl(ctrlA.url, null, { action: 'describeCapabilities' })).status, 401)
  assert.equal((await postControl(ctrlA.url, ctrlB.token, { action: 'describeCapabilities' })).status, 401)
  assert.equal((await postControl(ctrlA.url, ctrlA.token, { action: 'unknownAction' })).status, 400)
  assert.equal((await postControl(ctrlA.url, ctrlA.token, { action: 'show', command: 'unknown-cmd' })).status, 400)

  const capsA = await postControl(ctrlA.url, ctrlA.token, { action: 'describeCapabilities' })
  assert.equal(capsA.status, 200)
  assert.equal(capsA.body?.ok, true)

  const shortcutsB = await postControl(ctrlB.url, ctrlB.token, { action: 'describeHostShortcuts' })
  assert.equal(shortcutsB.status, 200)
  assert.equal(shortcutsB.body?.ok, true)
  assert.deepEqual(shortcutsB.body.hostShortcuts.map(c => c.id), [...EXPECTED_COMMANDS])

  for (const [label, instanceId, isoDir, copyDir] of [
    ['alpha', 'iso-alpha', dirA, appCopyA],
    ['beta', 'iso-beta', dirB, appCopyB],
  ]) {
    assert.ok((await fs.stat(path.join(isoDir, 'user-data'))).isDirectory(), `${label} 缺少 user-data/`)
    assert.ok((await fs.stat(path.join(isoDir, 'single-instance.json'))).isFile(), `${label} 缺少 single-instance.json`)
    const state = JSON.parse(await fs.readFile(path.join(isoDir, 'single-instance.json'), 'utf8'))
    assert.equal(state.desktopIdentifier, `${DESKTOP_ID_BASE}.${instanceId}`, `${label} desktopIdentifier 不匹配`)
    assert.equal(await pathExists(path.join(copyDir, 'user-data')), false, `${label} 不得污染本体同级 user-data/`)
  }

  // Host show -> hide emits valid onscreen fw-app-window-bounds; toggle works on beta.
  assert.equal((await postControl(ctrlA.url, ctrlA.token, { action: 'show', command: 'open-settings' })).status, 200)
  assert.equal((await postControl(ctrlA.url, ctrlA.token, { action: 'hide' })).status, 200)
  const boundsEvt = await procA.waitForEvent(
    e => e?.type === 'fw-app-window-bounds' && e.windowBounds?.width >= 320,
    'alpha fw-app-window-bounds',
    BOUNDS_EVENT_WAIT_MS,
  )
  assert.ok(boundsEvt.windowBounds.x > -9000 && boundsEvt.windowBounds.y > -9000, '上报边界不得为屏外坐标')
  assert.ok(boundsEvt.windowBounds.height >= 220)
  assert.equal((await postControl(ctrlB.url, ctrlB.token, { action: 'toggle' })).status, 200)
  assert.equal((await postControl(ctrlB.url, ctrlB.token, { action: 'toggle' })).status, 200)

  // Secondary-instance forwarding exits 0 with zero stdout events while primary stays alive.
  const forwarder = spawnTrackedApp(
    path.join(appCopyA, APP_EXE_REL),
    ['--fw-launched', '--fw-action', 'show', '--fw-mode', 'default', '--fw-command', 'open-main', '--instance', 'iso-alpha', '--data-dir', dirA],
    { cwd: appCopyA, env: sentinelA.env, activePids },
  )
  const fwdExit = await forwarder.waitExit(SHUTDOWN_EXIT_WAIT_MS)
  assert.equal(fwdExit, 0, `单实例二次转发进程应退出 0，实际=${fwdExit}`)
  assert.equal(forwarder.events.length, 0, '二次转发进程不应自行启动控制服务')
  assert.equal((await postControl(ctrlA.url, ctrlA.token, { action: 'hide' })).status, 200)
  assert.equal((await postControl(ctrlA.url, ctrlA.token, { action: 'describeCapabilities' })).status, 200)
  log(`PASS dual-concurrent-and-forwarding | alpha=${ctrlA.url} beta=${ctrlB.url}`)

  // Parallel graceful close returns HTTP 200 BEFORE teardown, exits 0, persists bounds, and cleans single-instance.json.
  const [closeA, closeB] = await Promise.all([
    postControl(ctrlA.url, ctrlA.token, { action: 'close' }),
    postControl(ctrlB.url, ctrlB.token, { action: 'close' }),
  ])
  assert.equal(closeA.status, 200)
  assert.equal(closeA.body?.ok, true)
  assert.equal(closeB.status, 200)
  assert.equal(closeB.body?.ok, true)

  const [exitA, exitB] = await Promise.all([procA.waitExit(), procB.waitExit()])
  assert.equal(exitA, 0, `alpha 优雅退出码应为 0，实际=${exitA}`)
  assert.equal(exitB, 0, `beta 优雅退出码应为 0，实际=${exitB}`)
  assert.equal(await pathExists(path.join(dirA, 'single-instance.json')), false, 'alpha 退出后应删除 single-instance.json')
  assert.equal(await pathExists(path.join(dirB, 'single-instance.json')), false, 'beta 退出后应删除 single-instance.json')

  // Verify persisted window-bounds.json & user-data/portable-marker.json survive restart cleanly.
  const savedBounds = JSON.parse(await fs.readFile(path.join(dirA, 'window-bounds.json'), 'utf8'))
  assert.ok(savedBounds.x > -9000 && savedBounds.y > -9000 && savedBounds.width >= 320 && savedBounds.height >= 220)
  const savedMarker = JSON.parse(await fs.readFile(path.join(dirA, 'user-data', 'portable-marker.json'), 'utf8'))
  assert.equal(savedMarker.persisted, 'keep-me')

  const procARestart = spawnTrackedApp(
    path.join(appCopyA, APP_EXE_REL),
    ['--fw-launched', '--fw-action', 'hide', '--fw-mode', 'default', '--instance', 'iso-alpha', '--data-dir', dirA],
    { cwd: appCopyA, env: sentinelA.env, activePids },
  )
  const restartReady = await procARestart.waitForEvent(e => e?.type === 'fw-app-control-ready', 'alpha restart ready')
  assert.equal((await postControl(restartReady.control.url, restartReady.control.token, { action: 'close' })).status, 200)
  assert.equal(await procARestart.waitExit(), 0)
  const markerAfterRestart = JSON.parse(await fs.readFile(path.join(dirA, 'user-data', 'portable-marker.json'), 'utf8'))
  assert.equal(markerAfterRestart.persisted, 'keep-me')

  await assertSentinelEmpty(sentinelA.dirs, 'alpha')
  await assertSentinelEmpty(sentinelB.dirs, 'beta')
  log('PASS graceful-close-restart-persistence-and-sentinel-clean')
}

async function verifyStandaloneAndDefaultPortable(sourceAppDir, workDir, activePids) {
  // 1. Standalone mode exercises tray install/cleanup and clean close.
  const standaloneCopy = path.join(workDir, 'app-standalone')
  await copyAppDirClean(sourceAppDir, standaloneCopy)
  const standaloneDir = path.join(workDir, 'iso-standalone')
  const sentinelSolo = await createSentinelEnv(workDir, 'standalone')

  const soloProc = spawnTrackedApp(
    path.join(standaloneCopy, APP_EXE_REL),
    ['--fw-action', 'hide', '--instance', 'solo', '--data-dir', standaloneDir],
    { cwd: standaloneCopy, env: sentinelSolo.env, activePids },
  )
  const soloReady = await soloProc.waitForEvent(e => e?.type === 'fw-app-control-ready', 'standalone ready')
  assert.equal((await postControl(soloReady.control.url, soloReady.control.token, { action: 'close' })).status, 200)
  assert.equal(await soloProc.waitExit(), 0)
  await assertSentinelEmpty(sentinelSolo.dirs, 'standalone')

  // 2. Cold-start `--fw-launched --fw-action close` exits 0 with zero directory creation.
  const closeOnlyDir = path.join(workDir, 'iso-close-only')
  const closeProc = spawnTrackedApp(
    path.join(standaloneCopy, APP_EXE_REL),
    ['--fw-launched', '--fw-action', 'close', '--instance', 'close-only', '--data-dir', closeOnlyDir],
    { cwd: standaloneCopy, env: sentinelSolo.env, activePids },
  )
  assert.equal(await closeProc.waitExit(), 0)
  assert.equal(await pathExists(closeOnlyDir), false, '冷启动 close 不应创建隔离目录')
  await assertSentinelEmpty(sentinelSolo.dirs, 'cold-start-close')

  // 3. Default flat portable layout (no --data-dir): user-data/ anchored to appDir, LOCALAPPDATA only allows FastWindow.
  const defaultCopy = path.join(workDir, 'app-default-portable')
  await copyAppDirClean(sourceAppDir, defaultCopy)
  const sentinelDefault = await createSentinelEnv(workDir, 'default-portable')
  const defProc = spawnTrackedApp(
    path.join(defaultCopy, APP_EXE_REL),
    ['--fw-launched', '--fw-action', 'hide', '--fw-mode', 'default', '--instance', 'default-qa'],
    { cwd: defaultCopy, env: sentinelDefault.env, activePids },
  )
  const defReady = await defProc.waitForEvent(e => e?.type === 'fw-app-control-ready', 'default-portable ready')
  assert.ok((await fs.stat(path.join(defaultCopy, 'user-data'))).isDirectory(), '默认模式须在装配根目录创建 user-data/')
  assert.equal((await postControl(defReady.control.url, defReady.control.token, { action: 'close' })).status, 200)
  assert.equal(await defProc.waitExit(), 0)
  await assertSentinelEmpty(sentinelDefault.dirs, 'default-portable', { ignoreKeys: ['LOCALAPPDATA'] })
  const localAppDataEntries = await fs.readdir(sentinelDefault.dirs.LOCALAPPDATA)
  assert.deepEqual(
    localAppDataEntries.filter(name => name !== 'FastWindow'),
    [],
    `default-portable 不得向 LOCALAPPDATA 写入非 FastWindow 目录: ${localAppDataEntries.join(', ')}`,
  )
  log('PASS standalone-tray-and-default-portable')
}

async function verifyPrecedence(sourceAppDir, workDir, activePids) {
  const appCopy = path.join(workDir, 'app-prec')
  await copyAppDirClean(sourceAppDir, appCopy)
  const exePath = path.join(appCopy, APP_EXE_REL)
  const fileDir = path.join(workDir, 'prec-from-file')
  const envDir = path.join(workDir, 'prec-from-env')
  const envUnusedDir = path.join(workDir, 'prec-env-unused')
  const cliDir = path.join(workDir, 'prec-from-cli')

  await fs.writeFile(
    path.join(appCopy, 'launch.local.json'),
    `${JSON.stringify({ instance: 'from-file', dataDir: fileDir }, null, 2)}\n`,
    'utf8',
  )

  const sentinel = await createSentinelEnv(workDir, 'prec')

  // 1. Env > launch.local.json
  const procEnv = spawnTrackedApp(
    exePath,
    ['--fw-launched', '--fw-action', 'hide', '--fw-mode', 'default'],
    {
      cwd: appCopy,
      env: { ...sentinel.env, [ENV_INSTANCE]: 'from-env', [ENV_DATA_DIR]: envDir },
      activePids,
    },
  )
  const envReady = await procEnv.waitForEvent(e => e?.type === 'fw-app-control-ready', 'env-over-file ready')
  assert.ok(await pathExists(path.join(envDir, 'user-data')), 'Env dataDir 未生效')
  assert.equal(await pathExists(fileDir), false, '被 Env 覆盖的 launch.local.json 目录不得被创建')
  const envState = JSON.parse(await fs.readFile(path.join(envDir, 'single-instance.json'), 'utf8'))
  assert.equal(envState.desktopIdentifier, `${DESKTOP_ID_BASE}.from-env`, `Env instance 未生效: ${envState.desktopIdentifier}`)
  assert.equal((await postControl(envReady.control.url, envReady.control.token, { action: 'close' })).status, 200)
  assert.equal(await procEnv.waitExit(), 0)

  // 2. CLI > Env > launch.local.json
  const procCli = spawnTrackedApp(
    exePath,
    ['--fw-launched', '--fw-action', 'hide', '--fw-mode', 'default', '--instance', 'from-cli', '--data-dir', cliDir],
    {
      cwd: appCopy,
      env: { ...sentinel.env, [ENV_INSTANCE]: 'from-env', [ENV_DATA_DIR]: envUnusedDir },
      activePids,
    },
  )
  const cliReady = await procCli.waitForEvent(e => e?.type === 'fw-app-control-ready', 'cli-over-env ready')
  assert.ok(await pathExists(path.join(cliDir, 'user-data')), 'CLI dataDir 未生效')
  assert.equal(await pathExists(envUnusedDir), false, '被 CLI 覆盖的 Env 目录不得被创建')
  assert.equal(await pathExists(fileDir), false, '被 CLI 覆盖的 launch.local.json 目录不得被创建')
  const cliState = JSON.parse(await fs.readFile(path.join(cliDir, 'single-instance.json'), 'utf8'))
  assert.equal(cliState.desktopIdentifier, `${DESKTOP_ID_BASE}.from-cli`, `CLI instance 未生效: ${cliState.desktopIdentifier}`)
  assert.equal((await postControl(cliReady.control.url, cliReady.control.token, { action: 'close' })).status, 200)
  assert.equal(await procCli.waitExit(), 0)

  // 3. launch.local.json-only tier (no CLI or Env overrides)
  const procFile = spawnTrackedApp(
    exePath,
    ['--fw-launched', '--fw-action', 'hide', '--fw-mode', 'default'],
    { cwd: appCopy, env: sentinel.env, activePids },
  )
  const fileReady = await procFile.waitForEvent(e => e?.type === 'fw-app-control-ready', 'launch-file-only ready')
  assert.ok(await pathExists(path.join(fileDir, 'user-data')), 'launch.local.json dataDir 未生效')
  const fileState = JSON.parse(await fs.readFile(path.join(fileDir, 'single-instance.json'), 'utf8'))
  assert.equal(fileState.desktopIdentifier, `${DESKTOP_ID_BASE}.from-file`, `launch.local.json instance 未生效: ${fileState.desktopIdentifier}`)
  assert.equal((await postControl(fileReady.control.url, fileReady.control.token, { action: 'close' })).status, 200)
  assert.equal(await procFile.waitExit(), 0)

  await assertSentinelEmpty(sentinel.dirs, 'precedence')
  log('PASS precedence | CLI > Env > launch.local.json')
}

async function main(argv) {
  const options = parseArgs(argv)
  if (options.help) {
    process.stdout.write(HELP_TEXT)
    return 0
  }
  if (!IS_WINDOWS) {
    log('SKIP: 当前非 Windows 宿主，跳过 Windows 实机隔离自检')
    return 0
  }

  const sourceAppDir = resolveAppDir(options, REPO_ROOT)
  const workDir = await fs.mkdtemp(path.join(os.tmpdir(), 'fw-snow-shot-iso-'))
  const activePids = new Set()
  try {
    await verifyInvalidOverrides(sourceAppDir, workDir, activePids)
    await verifyDualInstancesAndForwarding(sourceAppDir, workDir, activePids)
    await verifyStandaloneAndDefaultPortable(sourceAppDir, workDir, activePids)
    await verifyPrecedence(sourceAppDir, workDir, activePids)
    log(`ALL PASS | sourceAppDir=${sourceAppDir}`)
    return 0
  } finally {
    for (const pid of activePids) {
      killProcessTree(pid)
    }
    try {
      await fs.rm(workDir, { recursive: true, force: true })
    } catch (error) {
      process.stderr.write(`[verify-app-isolation] WARN: 清理临时目录失败 (${workDir}): ${error.message}\n`)
    }
  }
}

const isDirectRun =
  process.argv[1] !== undefined &&
  pathToFileURL(path.resolve(process.argv[1])).href === import.meta.url

if (isDirectRun) {
  main(process.argv.slice(2))
    .then(code => {
      process.exitCode = code
    })
    .catch(error => {
      process.stderr.write(`[verify-app-isolation] FAIL: ${error.message}\n`)
      process.exitCode = 1
    })
}
