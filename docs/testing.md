> 归属：[仓库总入口](../README.md) · [文档总索引](README.md)

# 测试与治理底座指南

本仓库叠加 `eucli-repo-base@0.1.0` 与 `eucli-test-base@0.10.1` 纯标准库 Go 跨栈测试与代码治理底座，通过根目录 `eucli-run.json` 统一收口本地与云端验证入口。

## 分层逻辑架构

1. **零污染支撑层（`.dev-tools/common/`）**：提供自隔离会话、哨兵目录、端口预占、跨平台进程树清扫、活动看门狗超时、零污染快照比对、性能基准与确定性造数引擎。
2. **独立验证原子层（`.dev-tools/cmd/verify-*` 与 `.dev-tools/general-verification-tools/verify-*`）**：纯 Go 底座覆盖静态 Go Lint、脱敏密钥扫描、严格一跳文档体检、单一事实源版本核验、多栈 Rust/TS/Python Lint 配置基线、硬编码超时基线、云端构建缓存互通、测试体系元自检、自隔离探针、造数验收、可复现构建与性能基准；应用级黑盒自检原子 `.dev-tools/general-verification-tools/verify-app-isolation/` 面向真实打包后的 `bin/snow_shot.exe` 执行双实例并发隔离、控制协议、单实例转发与四级覆写优先级实测；同级 Go 原子禁止互相导入，公共逻辑统一收口在 `common/`。
3. **动作编排与云端路由（`eucli-run.json` + `run-actions` + `ci-route`）**：
   - 本地日常快检：`go -C .dev-tools run ./cmd/run-actions --root .. verify-fast`（并行只读静态门禁 + 底座、脚本、配方与 `verify-app-isolation` 单元测试）；
   - 本地全量兜底：`go -C .dev-tools run ./cmd/run-actions --root .. verify-all-local`（不触发 C++ 重编）；
   - 真机应用双开隔离验收：`go -C .dev-tools run ./cmd/run-actions --root .. atom-verify-app-isolation`（或显式传 `--app-dir <便携装配目录>`，需已有构建产物）；
   - 重型全量默认云端路由：`go -C .dev-tools run ./cmd/run-actions --root .. verify-all`（经 `ci-route` 接管或触发 GitHub Actions）。

## 外来大仓适配边界（旧账封存、新账严管）

为在不破坏上游主体结构、便于持续同步上游更新的前提下严格守住工程红线，本仓采用四项确定性机制：

1. **外部只读子模块自动识别**：`verify-test-system` 与 `verify-lint-baseline` 动态读取根 `.gitmodules` 自动跳过 4 个独立上游子模块；`verify-doc-check` 与 `.github/workflows/doc-check.yml` 通过统一 `--ignore` 跳过外部子模块及上游打包器硬依赖的第三方法律声明文本（`licenses/**`、`**/THIRD_PARTY_NOTICES.md`）。
2. **单文件行数上限存量棘轮（`SIZE-01`）**：
   - 在 `.dev-tools/legacy-size-baseline.json` 冻结分叉基线时已超上限的上游老文件行数；
   - 老文件只许变短不许变长，一旦降至上限以内或被删除则要求移除棘轮条目；
   - 任何新文件、原本达标文件及 `.dev-tools/` 目录均严格执行生产 ≤ 1000 行 / 测试 ≤ 1500 行硬上限；
   - 按 XML 文件头精准识别 Qt Linguist `.ts` 翻译数据，避免误判为 TypeScript 源码。
3. **密钥扫描分叉基线**：工作区（`dir`）与暂存区（`staged`）保持 100% 全量脱敏扫描；Git 提交历史扫描通过 `--log-opts 238368182bd112c3e8e17d7f330cdbde3a610a51..HEAD` 从本 Fork 分叉基线起全量严查，避免上游早期废弃历史中的视觉快照误报干扰。
4. **版本单一事实源联动**：`scripts/fw-version.mjs --check` 与 `verify-ssot` 联合校验根 `release.json`、根 `CMakeLists.txt` 中 `SNOW_SHOT_VERSION` 与 `fw-app.json` 契约一致。

## 云端双轨轻重分离

- **秒级文档门禁（`.github/workflows/doc-check.yml`）**：极薄复用 `eucli-projects/eucli-doc-manager` 共享工作流，每次推送与 PR 必跑。
- **统一验证工作流（`.github/workflows/ci.yml`）**：忽略纯 `**/*.md` 文档变更，在 `ubuntu-latest` 与 `windows-latest` 双平台执行 `verify-all-local`（含 `atom-test-verify-app-isolation` 与 `fw-app.build.json` 配方单测，不触发耗时 C++ 编译）及 Go 竞态检测；并发组纳入 `github.event_name` 防止 push 与 PR 互取消。
- **云端重型预热与缓存实测（`.github/workflows/build-windows-cache.yml`）**：纯 `workflow_dispatch` 手动触发，完成 L1-L6 缓存装配便携包后，立即对 `artifacts/snow-shot-<version>-portable-stage` 执行 `verify-app-isolation` 实机双开验收，通过后上传产物并串联 FastWindow 商店离线预演（`dry_run: true`）；与发布流共用 `.github/actions/setup-snow-shot-windows` 缓存层（由 `verify-build-cache` 静态门禁守护）。
- **云端手动发版（`.github/workflows/release.yml`）**：纯 `workflow_dispatch` 手动触发，与日常 CI 解耦，复用同一套 L1-L6 缓存；在上传 `fw-app-raw` 并进入商店发布作业前强制执行 `verify-app-isolation` 真机隔离门禁，不通过立即快速失败。

## 按仓占位入口裁剪与待办

按纯原生 C++/Qt + Rust 桌面应用形态，已裁剪不适用的 `verify-extension-install` 与 `verify-frontend-governance`，并已实装摘牌 `verify-build-cache`，当前保留以下 7 颗占位入口挂入 `verify-placeholders` 待业务改造阶段逐步实装摘牌：

- `verify-functional`、`verify-service-auth`、`verify-data-migration`、`verify-subprocess-safety`、`verify-security-policy`、`verify-path-centralization`、`verify-visual-tokens`。

## 测试数据生成器

日常开发、联调与故障复现优先使用 `.dev-tools/cmd/eucli-testdata`（`testdata-list` 查看主题与预设，经 `--out <外部目录>` 注入干净隔离数据），避免手搓脏数据或向源码树提交成品数据库夹具。
