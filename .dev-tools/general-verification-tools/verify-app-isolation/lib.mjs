import assert from 'node:assert/strict'
import { spawn, spawnSync } from 'node:child_process'
import fs from 'node:fs/promises'
import fssync from 'node:fs'
import http from 'node:http'
import path from 'node:path'
import process from 'node:process'

export const IS_WINDOWS = process.platform === 'win32'
export const APP_ID = 'snow-shot'
export const APP_EXE_REL = path.join('bin', 'snow_shot.exe')
export const ENV_INSTANCE = 'SNOW_SHOT_INSTANCE'
export const ENV_DATA_DIR = 'SNOW_SHOT_DATA_DIR'
export const DESKTOP_ID_BASE = 'com.snowshot.app'
export const EXPECTED_COMMANDS = Object.freeze(['open-main', 'open-settings'])
export const SKIP_COPY_NAMES = new Set([
  'user-data',
  'window-bounds.json',
  'single-instance.json',
  'launch.local.json',
])

export const STARTUP_READY_WAIT_MS = 25_000
export const SHUTDOWN_EXIT_WAIT_MS = 12_000
export const INVALID_EXIT_WAIT_MS = 12_000
export const HTTP_CONTROL_WAIT_MS = 6_000
export const BOUNDS_EVENT_WAIT_MS = 8_000

export const HELP_TEXT = `应用级实机隔离自检器（verify-app-isolation）

用法：
  node .dev-tools/general-verification-tools/verify-app-isolation/run.mjs [选项]

选项：
  --app-dir <dir>       复用指定 Windows 桌面便携装配目录（含 bin/snow_shot.exe）
  --build-if-missing    默认装配目录缺失时调用 scripts/package-fw-app.ps1 构建（默认关闭）
  -h, --help            显示本帮助
`

export function parseArgs(argv) {
  const options = {
    appDir: '',
    buildIfMissing: false,
    help: false,
  }
  for (let i = 0; i < argv.length; i += 1) {
    const arg = argv[i]
    if (arg === '--app-dir') {
      const val = argv[i + 1]
      if (!val || val.startsWith('-')) throw new Error('参数 --app-dir 缺少取值')
      options.appDir = val
      i += 1
    } else if (arg === '--build-if-missing') {
      options.buildIfMissing = true
    } else if (arg === '-h' || arg === '--help') {
      options.help = true
    } else {
      throw new Error(`未知参数: ${arg}`)
    }
  }
  return options
}

export function parseStdoutJsonLine(line) {
  const trimmed = String(line || '').trim()
  if (!trimmed.startsWith('{')) return null
  try {
    return JSON.parse(trimmed)
  } catch {
    return null
  }
}

export function resolveDefaultStageDir(repoRoot) {
  const releasePath = path.join(repoRoot, 'release.json')
  const raw = JSON.parse(fssync.readFileSync(releasePath, 'utf8'))
  const version = typeof raw?.version === 'string' ? raw.version.trim() : ''
  if (!version) {
    throw new Error(`release.json 缺少有效的 version 字段: ${releasePath}`)
  }
  return path.join(repoRoot, 'artifacts', `snow-shot-${version}-portable-stage`)
}

export function log(message) {
  process.stdout.write(`[verify-app-isolation] ${message}\n`)
}

export function killProcessTree(pid) {
  if (!pid) return
  if (IS_WINDOWS) {
    spawnSync('taskkill', ['/PID', String(pid), '/T', '/F'], {
      stdio: 'ignore',
      windowsHide: true,
    })
  } else {
    try {
      process.kill(pid, 'SIGKILL')
    } catch {
      // Ignore already exited processes.
    }
  }
}

export async function pathExists(target) {
  try {
    await fs.access(target)
    return true
  } catch {
    return false
  }
}

export async function copyAppDirClean(srcDir, dstDir) {
  await fs.mkdir(dstDir, { recursive: true })
  const entries = await fs.readdir(srcDir, { withFileTypes: true })
  for (const entry of entries) {
    if (SKIP_COPY_NAMES.has(entry.name.toLowerCase())) continue
    const src = path.join(srcDir, entry.name)
    const dst = path.join(dstDir, entry.name)
    if (entry.isDirectory()) {
      await fs.cp(src, dst, { recursive: true })
    } else if (entry.isFile()) {
      await fs.copyFile(src, dst)
    }
  }
}

export async function createSentinelEnv(baseDir, label, extraEnv = {}) {
  const sentinelRoot = path.join(baseDir, `sentinel-${label}`)
  const dirs = {
    APPDATA: path.join(sentinelRoot, 'appdata'),
    LOCALAPPDATA: path.join(sentinelRoot, 'localappdata'),
    HOME: path.join(sentinelRoot, 'home'),
    XDG_CONFIG_HOME: path.join(sentinelRoot, 'xdg-config'),
    XDG_DATA_HOME: path.join(sentinelRoot, 'xdg-data'),
    XDG_CACHE_HOME: path.join(sentinelRoot, 'xdg-cache'),
  }
  for (const dir of Object.values(dirs)) {
    await fs.mkdir(dir, { recursive: true })
  }
  const env = { ...process.env }
  delete env[ENV_INSTANCE]
  delete env[ENV_DATA_DIR]
  Object.assign(env, dirs, extraEnv)
  return { sentinelRoot, dirs, env }
}

export async function assertSentinelEmpty(dirs, label, { ignoreKeys = [] } = {}) {
  const skip = new Set(ignoreKeys)
  for (const [key, dir] of Object.entries(dirs)) {
    if (skip.has(key)) continue
    const entries = await fs.readdir(dir)
    assert.equal(
      entries.length,
      0,
      `${label} 越界写入哨兵目录 ${key} (${dir}): ${entries.join(', ')}`,
    )
  }
}

export function postControl(url, token, body) {
  return new Promise((resolve, reject) => {
    const parsed = new URL('/control', url)
    const payload = Buffer.from(JSON.stringify(body), 'utf8')
    const headers = {
      'Content-Type': 'application/json',
      'Content-Length': payload.length,
      Connection: 'close',
    }
    if (token !== null && token !== undefined) {
      headers['X-FW-Control-Token'] = token
    }
    const req = http.request(
      {
        hostname: parsed.hostname,
        port: Number(parsed.port),
        path: parsed.pathname,
        method: 'POST',
        headers,
      },
      res => {
        const chunks = []
        res.on('data', chunk => chunks.push(chunk))
        res.on('end', () => {
          const text = Buffer.concat(chunks).toString('utf8')
          if (!text) {
            resolve({ status: res.statusCode, body: null })
            return
          }
          try {
            resolve({ status: res.statusCode, body: JSON.parse(text) })
          } catch (error) {
            reject(new Error(`控制响应非合法 JSON (status=${res.statusCode}): ${error.message}; body=${text}`))
          }
        })
      },
    )
    req.setTimeout(HTTP_CONTROL_WAIT_MS, () => {
      req.destroy(new Error('控制请求超时'))
    })
    req.on('error', reject)
    req.write(payload)
    req.end()
  })
}

export function spawnTrackedApp(exePath, args, { cwd, env, activePids }) {
  const child = spawn(exePath, args, {
    cwd,
    env,
    stdio: ['ignore', 'pipe', 'pipe'],
    windowsHide: true,
  })
  if (child.pid) activePids.add(child.pid)
  const events = []
  const listeners = new Set()
  const stderrChunks = []
  let stdoutBuf = ''
  let closed = false
  let closeCode = null

  const emitLine = line => {
    const parsed = parseStdoutJsonLine(line)
    if (!parsed) return
    events.push(parsed)
    for (const fn of [...listeners]) fn(parsed)
  }

  child.stderr.on('data', chunk => stderrChunks.push(chunk.toString('utf8')))
  child.stdout.on('data', chunk => {
    stdoutBuf += chunk.toString('utf8')
    let idx = stdoutBuf.indexOf('\n')
    while (idx >= 0) {
      emitLine(stdoutBuf.slice(0, idx))
      stdoutBuf = stdoutBuf.slice(idx + 1)
      idx = stdoutBuf.indexOf('\n')
    }
  })

  child.once('exit', () => {
    if (child.pid) activePids.delete(child.pid)
  })
  child.once('close', code => {
    if (stdoutBuf.trim()) {
      emitLine(stdoutBuf)
      stdoutBuf = ''
    }
    closed = true
    closeCode = code
  })

  return {
    child,
    events,
    stderrText: () => stderrChunks.join(''),
    waitForEvent(predicate, label, timeoutMs = STARTUP_READY_WAIT_MS) {
      const existing = events.find(predicate)
      if (existing) return Promise.resolve(existing)
      if (closed) {
        return Promise.reject(new Error(`等待 ${label} 前进程已退出 (code=${closeCode})；stderr=${stderrChunks.join('')}`))
      }
      return new Promise((resolve, reject) => {
        const timer = setTimeout(() => {
          cleanup()
          reject(new Error(`等待 ${label} 超时；stderr=${stderrChunks.join('')}`))
        }, timeoutMs)
        const onClose = code => {
          cleanup()
          const matchedAfterClose = events.find(predicate)
          if (matchedAfterClose) {
            resolve(matchedAfterClose)
            return
          }
          reject(new Error(`等待 ${label} 前进程退出 (code=${code})；stderr=${stderrChunks.join('')}`))
        }
        const onEvent = evt => {
          if (predicate(evt)) {
            cleanup()
            resolve(evt)
          }
        }
        const cleanup = () => {
          clearTimeout(timer)
          child.off('close', onClose)
          listeners.delete(onEvent)
        }
        listeners.add(onEvent)
        child.once('close', onClose)
      })
    },
    waitExit(timeoutMs = SHUTDOWN_EXIT_WAIT_MS) {
      if (closed) return Promise.resolve(closeCode)
      return new Promise((resolve, reject) => {
        const timer = setTimeout(() => {
          killProcessTree(child.pid)
          reject(new Error(`等待进程退出超时 (${timeoutMs}ms)`))
        }, timeoutMs)
        child.once('close', code => {
          clearTimeout(timer)
          resolve(code)
        })
      })
    },
  }
}

export function resolveAppDir(options, repoRoot) {
  if (options.appDir) {
    const dir = path.resolve(options.appDir)
    if (!fssync.existsSync(path.join(dir, APP_EXE_REL))) {
      throw new Error(`--app-dir 未包含 ${APP_EXE_REL}: ${dir}`)
    }
    return dir
  }
  const defaultStageDir = resolveDefaultStageDir(repoRoot)
  if (fssync.existsSync(path.join(defaultStageDir, APP_EXE_REL))) {
    return defaultStageDir
  }
  if (!options.buildIfMissing) {
    throw new Error(
      `找不到已装配的 ${APP_EXE_REL} (${defaultStageDir})；请通过 --app-dir <dir> 指定便携装配目录，或先执行 package 动作 / 显式传入 --build-if-missing`,
    )
  }
  log('装配目录缺失且已显式指定 --build-if-missing，调用 scripts/package-fw-app.ps1 构建便携包...')
  const build = spawnSync('pwsh', ['-NoProfile', '-File', 'scripts/package-fw-app.ps1'], {
    cwd: repoRoot,
    stdio: 'inherit',
    windowsHide: true,
  })
  if (build.error || build.status !== 0) {
    throw new Error(`自动执行 package-fw-app.ps1 失败 (status=${build.status ?? 'null'})`)
  }
  if (!fssync.existsSync(path.join(defaultStageDir, APP_EXE_REL))) {
    throw new Error(`package-fw-app.ps1 完成后仍缺少 ${APP_EXE_REL}: ${defaultStageDir}`)
  }
  return defaultStageDir
}
