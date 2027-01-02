> 归属：[应用级黑盒验证插件目录](../README.md)

# `verify-app-isolation`：真实桌面双开隔离与控制协议自检

通过独立复制装配目录并注入 6 项哨兵环境变量，同机并发拉起真实 `bin/snow_shot.exe` 验证 FastWindow v5 桌面契约、`user-data/` 扁平便携自隔离、单实例转发、宿主快捷命令、四级参数覆盖优先级与进程树零泄漏。

## 用法

```powershell
node .dev-tools/general-verification-tools/verify-app-isolation/run.mjs [--app-dir <dir>] [--build-if-missing] [--help]
```

- `--app-dir <dir>`：指定已装配的便携目录（含 `bin/snow_shot.exe`）；省略时默认解析 `artifacts/snow-shot-<release.json version>-portable-stage`。
- `--build-if-missing`：默认关闭（避免在无编译产物的轻量 CI 宿主上误触发耗时 C++ 编译）；显式传入且默认目录缺失时自动调用 `scripts/package-fw-app.ps1`。

## 覆盖场景

1. **非法覆写快速失败**：校验非法 `--data-dir`、`--instance`、`SNOW_SHOT_DATA_DIR`、`SNOW_SHOT_INSTANCE` 与损坏/含未知键的 `launch.local.json`（锚定于装配根目录）均以退出码 `2` 快速失败、输出含 `启动配置非法` 的诊断、零创建 `user-data/` 且 6 项哨兵目录全空。
2. **双实例并发自隔离与控制协议**：同时拉起 `iso-alpha` 与 `iso-beta` 两份真实 `bin/snow_shot.exe`，断言 `fw-app-control-ready` 严格先于 `fw-app-commands`、独立端口与令牌、缺/错令牌 `401`、未知动作与未知命令 `400`、`describeCapabilities` 与 `describeHostShortcuts` 返回 `200`（声明 `open-main` 与 `open-settings`）、`show`/`hide` 上报合法屏内 `fw-app-window-bounds`、`toggle` 切换、二次启动单实例转发快速退出 `0` 且不重复起服务、并发优雅 `close` 先返回 `200` 再退出 `0`、清理 `single-instance.json`、落盘合法 `window-bounds.json`、重启后 `user-data/` 持久化数据保留且 6 项哨兵目录全空。
3. **独立托盘态、冷启动关闭与默认便携态**：校验不带 `--fw-launched` 的独立托盘生命周期与干净关闭、冷启动 `--fw-launched --fw-action close` 零目录创建退出 `0`，以及默认便携模式（无 `--data-dir`）仅在装配根目录创建 `user-data/`、退出 `0`、其余哨兵目录全空且 `LOCALAPPDATA` 最多仅含 `FastWindow`（绝无 `SnowShot` 目录）。
4. **四级覆写优先级（`CLI > Env > launch.local.json`）**：端到端验证三层覆写生效顺序，被覆盖的低优先级目录绝不被创建，`single-instance.json` 内 `desktopIdentifier`（`com.snowshot.app.<instance>`）与胜出层级严格一致，且 6 项哨兵目录全空。
