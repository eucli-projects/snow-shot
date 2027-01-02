> 归属：[仓库总入口](../README.md) · [文档总索引](README.md)

# 本 Fork 改动说明

本仓库基于开源项目 [mg-chao/snow-shot](https://github.com/mg-chao/snow-shot) 维护，面向 FastWindow 桌面生态做增量适配与统一工程治理；本分支继续遵守上游多协议结构（主程序及相关组件遵循 GPL-3.0-or-later，相关子模块保留原有 GPL-3.0-only / Apache-2.0 协议与第三方声明），并在此清晰标注相对上游的修改范围。

## 上游基线

- **上游仓库**：`https://github.com/mg-chao/snow-shot`
- **基线提交**：`238368182bd112c3e8e17d7f330cdbde3a610a51`（2027-01-01）
- **同步策略**：保留上游主体业务代码与四大独立子模块（`simd-paddle-ocr-rs`、`snow-draw-engine`、`snow_draw_qt`、`snow-updater`）原貌，后续以挑拣合并方式跟进上游更新。

## 相对上游的新增与调整

1. **工程地基与测试治理底座（`eucli-repo-base@0.1.0` + `eucli-test-base@0.10.1`）**：
   - 新增与产品源码物理隔离的纯标准库 Go 验证与治理底座 `.dev-tools/`（按纯原生桌面应用形态裁剪不适用的 Web 前端治理与扩展安装占位，保留 8 颗适用占位入口）；
   - 新增统一动作清单 `eucli-run.json`、模板版本印记 `eucli-templates.json`、静态密钥扫描基线 `.gitleaks.toml`；
   - 合并更新根 `.gitattributes`（全局 LF + Windows 脚本 CRLF，完整保留上游 `.onnx`/`.dll` 与 5 项 vcpkg ABI 锁定规则）及 `.gitignore`；
   - 为上游 200+ 存量超长文件建立单向收敛棘轮清单（`.dev-tools/legacy-size-baseline.json`，只许减不许增，新增文件严格执行单文件行数上限；并按内容头识别 Qt Linguist XML 翻译文件避免误判），同时自动读取 `.gitmodules` 跳过外部只读子模块；
   - 为自有仓内 Rust Workspace（`snow-crates/`、`snow_rust_ffi/`、`snow_shot/rust/snow-shot-mcp/`）补齐 Clippy 反敷衍严格基线；
   - 将 `snow_shot/tests/mcp_stdio_tests.py` 两处测试假密钥字面量改为运行时拼接（不改测试语义，零测试目录白名单），历史密钥扫描以本 Fork 基线提交起算；
   - 为上游音频测试大样本目录（`snow-crates/crates/snow-audio-recorder/tests/`）补齐局部 `.gitattributes`（`* -text`），并移除两处上游发版脚本中的硬编码宿主机路径示例。
2. **外来仓文档转正与流程整理**：
   - 将原 `AGENTS.md` 与 `.cursor/rules/related-tests.mdc` 中的有效构建、编码、国际化与聚焦测试规范吸收至 [docs/development.md](development.md) 后移除 AI 工具污染文件；
   - 清理上游社区模板（`CONTRIBUTING.md`）、重复中文根 README、原作者微软商店隐私审核草稿、过程测试备忘，以及原作者 Homebrew/Scoop/WinGet 自动发版工作流；
   - 规范 6 篇上游大写技术文档命名，重构根 `README.md` 一跳直达总目录，并接入轻重分离的云端文档门禁 `.github/workflows/doc-check.yml` 与统一验证流 `.github/workflows/ci.yml`。
3. **FastWindow v5 桌面运行时、自隔离与云端商店发布接入**：
   - 新增 FastWindow v5 桌面运行时基础设施（`snow_shot/src/fastwindow/`）：支持本地受控 HTTP 通道（`fw-app-control-ready` / `fw-app-commands` / `fw-app-window-bounds` 事件与令牌鉴权）、`open-main`/`open-settings` 宿主快捷命令、单实例二次启动转发、优雅退出落盘 `window-bounds.json`，以及 `user-data/` 扁平便携自隔离；
   - 实现四级启动配置覆写（`CLI > Env > launch.local.json > 默认值`），支持 `--instance` / `--data-dir` 与 `SNOW_SHOT_INSTANCE` / `SNOW_SHOT_DATA_DIR`，非法覆写退出码 `2` 快速失败且零目录污染，生效覆写时在界面角落呈现可见标识；
   - 新增 FastWindow 应用清单 `fw-app.json`、标准装配构建配方 `fw-app.build.json`、版本单一事实源 `release.json` 及版本/配方核验脚本与单测（`scripts/fw-version.mjs`、`scripts/tests/fw-package.test.mjs`）；
   - 新增应用级黑盒实机隔离自检原子 `.dev-tools/general-verification-tools/verify-app-isolation/`（单元测试纳入 `verify-unit`，真机双开验收接入 `build-windows-cache.yml` 与 `release.yml` 上传产物前的硬门禁）；
   - 新增手动触发云端发布工作流 `.github/workflows/release.yml` 与云端缓存预热工作流 `.github/workflows/build-windows-cache.yml`，共享复合动作 `.github/actions/setup-snow-shot-windows`（L1-L6 多层缓存互通并由 `verify-build-cache` 静态门禁守护），由 `scripts/package-fw-app.ps1` 装配确定性便携包并对接组织统一领域发布中枢 `eucli-projects/fast-window-release-workflows`；
   - 在 `scripts/package-snow-shot.ps1` 的 Windows 系统 DLL 导入白名单中补充标准系统库 `wevtapi.dll`（适配 GitHub `windows-2025-vs2026` / MSVC 14.52 静态运行时自动引入的 Windows Event Log 系统依赖）；
   - 为云端发版增加环境变量一键开关 `SNOW_DISABLE_LTCG=1`（默认开启极速正式模式：保留 `-O2` 正式优化与静态单文件形态，仅关闭耗时的跨模块 `/GL`+`/LTCG` 全局重链接，将改代码后的链接耗时从 ~23 分钟压至分钟级；工作流勾选 `enable_ltcg=true` 即可一键切回上游完整 LTCG 模式）。

## 保持上游原样的部分

- **应用核心业务代码**：`snow_shot/`、`snow_image/`、`ant_design_qt/`、`snow_memory/`、`snow-crates/` 核心业务实现与四大 Git 子模块保持上游原貌，未做破坏性功能删减。
- **许可与第三方声明资产**：根 `LICENSE.md`、`licenses/`、`snow_shot/THIRD_PARTY_NOTICES.md`、`ant_design_qt/THIRD_PARTY_NOTICES.md` 与上游许可收集脚本保持原样，确保 GPL-3.0 与第三方声明完整可审计。
