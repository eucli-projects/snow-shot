# Snow Shot (FastWindow Edition)

基于开源项目 [mg-chao/snow-shot](https://github.com/mg-chao/snow-shot) 维护的跨平台截图、标注、贴图、本地 OCR 与录屏桌面工具，面向 **FastWindow** 桌面生态做增量适配与统一工程治理；叠加 `eucli-repo-base@0.1.0` 与 `eucli-test-base@0.10.1` 纯标准库 Go 跨栈测试与代码治理底座。

**职责与边界**
- 负责：保留上游完整的截图、长截图、标注、贴图、离线 OCR、录屏与 MCP 能力，并在此基础上增量接入 FastWindow 生态、统一测试治理与云端商店发布体系。
- 许可与改动说明：本仓库沿用上游多协议许可结构（主程序及相关组件遵循 GPL-3.0-or-later，部分组件保留 GPL-3.0-only / Apache-2.0，详见 [LICENSE.md](LICENSE.md)）；本分支相对上游的全部修改记录见 [本 Fork 改动说明](docs/fork.md)。

## 场景速查

- **快速本地自检**：执行 `go -C .dev-tools run ./cmd/run-actions --root .. verify-fast`（并行只读静态门禁 + 底座与版本契约单测）。
- **离线全量验收**：执行 `go -C .dev-tools run ./cmd/run-actions --root .. verify-all-local`（或由 `verify-all` 经 `ci-route` 默认路由至云端 CI）。
- **版本单一事实源核验**：执行 `node scripts/fw-version.mjs --check`（校验 `release.json`、`CMakeLists.txt` 与 `fw-app.json` 一致性）。
- **造隔离测试数据**：执行 `go -C .dev-tools run ./cmd/eucli-testdata list` 查看预设与主题，再以 `--out <外部目录>` 注入。

## 完整总目录

### 一、核心文档与平台构建（[文档总索引](docs/README.md)）

| 文档 | 干嘛的 | 什么时候翻阅 |
| --- | --- | --- |
| [本 Fork 改动说明](docs/fork.md) | 相对上游 `mg-chao/snow-shot` 的基线、改动范围与 GPL-3.0 变更声明 | 核对改动边界、合规声明或挑拣合并上游更新前 |
| [开发、构建与编码规范](docs/development.md) | 模块结构、多协议边界、Windows/macOS 构建预设、聚焦测试与国际化规则 | 初次接手、本地编译、调试或准备业务改动时 |
| [测试与治理底座指南](docs/testing.md) | 纯 Go 底座架构、存量超长文件棘轮、密钥分叉基线与双轨云端 CI | 跑本地/云端验证、排查门禁或补齐业务测试插槽时 |
| [Windows ARM64 构建指南](docs-windows-arm64-build.md) | Windows ARM64 原生/交叉编译工具链、验证与打包说明（上游） | 涉及 Windows ARM64 构建或发布验证时 |
| [macOS 构建指南](docs-macos-build.md) | macOS 15+ Xcode、静态 Qt、签名、OCR 与 DMG 打包说明（上游） | 涉及 macOS 平台构建、签名或打包时 |
| [上游发布与更新机制参考](docs/snow-shot-releases.md) | 上游 Qt 特征策略、Mini 变体、便携存储与更新机制（上游） | 查阅上游原生打包、便携数据目录或更新器契约时 |
| [上游 MSIX 打包参考](docs/snow-shot-msix.md) | 上游 Microsoft Store MSIX 通道配置参考（上游） | 查阅 Store 通道与独立版差异时 |
| [多协议许可声明](LICENSE.md) | 全仓各组件及子模块的开源许可范围与版权归属声明 | 核对许可边界或新增依赖前 |

### 二、应用与原生组件技术文档（上游保留）

| 文档 | 干嘛的 | 什么时候翻阅 |
| --- | --- | --- |
| [MCP 接入说明](snow_shot/mcp.md) | 本地 Snow Shot MCP stdio 桥接架构、配置与客户端接入 | 调试或扩展 MCP 能力时 |
| [MCP 能力清单](snow_shot/mcp-capabilities.md) | MCP 暴露的工具、资源、提示词与契约列表 | 核对 MCP 工具与参数契约时 |
| [MCP 验收记录](snow_shot/mcp-validation.md) | MCP 协议端到端验证用例与检查项 | 变更 MCP 桥接或服务端接口后 |
| [滚动截图诊断指南](snow_shot/scrolling-diagnostics.md) | 滚动长截图拼接诊断日志与排障流程 | 排查滚动截图拼接异常或性能回退时 |
| [应用诊断说明](snow_shot/docs/diagnostics.md) | 日志轮转、Crashpad 本地崩溃收集与诊断导出机制 | 排查崩溃转储或诊断导出行为时 |
| [设置表单字段约定](snow_shot/docs/formfields.md) | 设置页表单组件布局与字段约定 | 修改设置界面控件时 |
| [贴图窗口动作契约](snow_shot/docs/pinned-window-actions.md) | 贴图窗口右键与快捷动作语义 | 修改贴图交互或扩展动作时 |
| [国际化目录说明](snow_shot/i18n/README.md) | 按特性拆分的翻译目录结构与合并流程 | 新增或修改用户可见文案时 |
| [OCR 模型与资产清单](snow_shot/packaging/ocr-models.md) | 离线 OCR 模型清单、哈希校验与运行时协作说明 | 改动 OCR 资产加载或打包清单时 |
| [安装包载荷目录说明](snow_shot/packaging/payload/README.md) | Windows 打包载荷目录结构说明 | 改动原生打包脚本前 |
| [OCR 进程二进制协议](snow-crates/crates/snow-ocr-process/protocol.md) | 主进程与独立 OCR 工作进程的通信协议规范 | 修改 OCR 进程间通信或握手版本时 |
| [Windows 截图性能笔记](snow-crates/crates/snow-capture/windows-screenshot-performance.md) | Windows 截屏采集链路性能分析 | 优化或调试 Windows 截屏耗时时 |
| [录屏激光笔轨迹说明](snow-crates/crates/snow-recording-runtime/laser-trail.md) | 录屏激光笔轨迹渲染模型说明 | 修改录屏视觉特效时 |
| [macOS 媒体采集与编码说明](snow-crates/docs/macos-media.md) | macOS 独立媒体采集与编码基线说明 | 改动 macOS 录屏采集模块时 |
| [Rust 基准测试支撑](snow-crates/benchmark-support/README.md) | Rust 侧性能基准辅助工具说明 | 编写或运行 Rust 性能基准时 |
| [Rust 内存管理组件 (`snow-memory`)](snow-crates/crates/snow-memory/README.md) | Rust 侧内存清理与统计辅助包说明 | 调整内存回收策略时 |
| [C++ 内存库 (`snow_memory`)](snow_memory/README.md) | C++ 侧内存封装库说明 | 调整 C++ 内存封装层时 |
| [录屏 C FFI (`snow-recording-c`)](snow-crates/crates/snow-recording-c/README.md) | 录屏 Rust-to-C 桥接层说明 | 调整录屏 FFI 接口时 |
| [录屏导出测试夹具说明](snow-crates/crates/snow-recording-export/tests/fixtures/README.md) | 录屏导出测试用例夹具说明 | 维护录屏导出单测时 |
| [划词取字核心 (`snow-selected-text`)](snow-crates/crates/snow-selected-text/README.md) | 跨平台选中文本获取 Rust 实现说明 | 改动划词取字功能时 |
| [划词取字 C 桥接 (`snow-selected-text-c`)](snow-crates/crates/snow-selected-text-c/README.md) | 划词取字 C FFI 边界说明 | 调整取字 FFI 接口时 |
| [智能窗口选区 (`snow-ui-selector`)](snow-crates/crates/snow-ui-selector/README.md) | Windows/macOS UI 元素智能框选实现说明 | 调整智能选区探测时 |
| [Ant Design Qt 图标包](ant_design_qt/packages/ant_design_icons_qt/README.md) | Qt 图标生成与引用说明 | 新增或维护 Qt 图标资源时 |
| [颜色选择器性能工具](ant_design_qt/tools/color-picker-perf/README.md) | 颜色选择器基准测试工具说明 | 排查颜色选择器渲染性能时 |
| [日期选择器性能工具](ant_design_qt/tools/date-picker-perf/README.md) | 日期选择器基准测试工具说明 | 排查日期选择器渲染性能时 |
| [vcpkg x265 覆写端口](cmake/vcpkg-overlay-ports/x265/README.md) | x265 8-bit 编码器覆写端口说明 | 调整 vcpkg 视频编码依赖时 |
| [Homebrew 渠道模板说明](homebrew/README.md) | 上游 Homebrew 脚手架脚本参考目录说明 | 维护或回归测试上游脚本夹具时 |
| [测试字体支撑说明](test-support/fonts/README.md) | 离线确定性测试字体资产说明 | 维护渲染与布局测试字体时 |

### 三、底座支撑与编排工具（[开发工具总索引](.dev-tools/README.md)）

| 模块 / 工具 | 干嘛的 | 什么时候翻阅 |
| --- | --- | --- |
| [共享支撑底座 (`common/`)](.dev-tools/common/README.md) | 零依赖公共支撑：自隔离会话、进程树回收、哨兵目录、零污染守卫、造数引擎与 CI 路由 | 扩展验证原子、接入业务造数主题或编写隔离工具时 |
| [跨平台动作执行器 (`run-actions`)](.dev-tools/cmd/run-actions/README.md) | 读取 `eucli-run.json` 顺序或有界并行编排薄封装动作，防循环调用并透传退出码 | 本地或云端 CI 触发组合验证动作时 |
| [云端 CI 路由器 (`ci-route`)](.dev-tools/cmd/ci-route/README.md) | 将 `verify-all` / `verify-instances` 默认路由至云端 CI 并保留 `*-local` 离线兜底 | 调整云端验证路由或离线排障时 |
| [测试数据生成器 (`eucli-testdata`)](.dev-tools/cmd/eucli-testdata/README.md) | 测试数据即代码命令行（`list` / `generate` / `clean`），外部目录注入与安全回收 | 日常开发、联调、压测与复现缺陷生成隔离数据时 |
| [应用验证工具总目录 (`general-verification-tools/`)](.dev-tools/general-verification-tools/README.md) | 面向真实桌面产物的应用级黑盒验证原子集合 | 扩展或查阅实机验收工具时 |
| [真实双开隔离自检 (`verify-app-isolation`)](.dev-tools/general-verification-tools/verify-app-isolation/README.md) | 拉起真实 `bin/snow_shot.exe` 双实例验收 `user-data/`、单实例转发、宿主快捷命令、覆写优先级与控制协议 | 本地或 Windows 云端编译/发布流执行实机隔离验收时 |

### 四、独立验证原子（`eucli-test-base@0.10.1` 纯标准库 Go）

| 验证原子 | 干嘛的 | 覆盖边界 |
| --- | --- | --- |
| [verify-doc-check](.dev-tools/cmd/verify-doc-check/README.md) | 静态文档体检原子 | `edm` 严格模式死链、野文档、一跳硬门禁（隔离外部子模块与第三方许可文本）及双项负向反证 |
| [verify-secret-scan](.dev-tools/cmd/verify-secret-scan/README.md) | 静态密钥扫描原子 | 工作区、暂存区与本 Fork 历史 `gitleaks` 脱敏扫描及运行时陷阱负向反证 |
| [verify-static-lint](.dev-tools/cmd/verify-static-lint/README.md) | Go 静态代码检查原子 | `.dev-tools` Go 模块的 `gofmt`、`go build`、`go vet`、`golangci-lint`（14 项 v2 基线 + `depguard` + `forbidigo`） |
| [verify-ssot](.dev-tools/cmd/verify-ssot/README.md) | 单一事实源基线原子 | 自动核对 `release.json` 等受管根清单版本一致性并输出单一事实源核查引导 |
| [verify-lint-baseline](.dev-tools/cmd/verify-lint-baseline/README.md) | 多栈 Lint 配置基线原子 | 递归校验自有 Rust 包 Clippy 严格基线（自动跳过 `.gitmodules` 外部只读子模块） |
| [verify-timeout-baseline](.dev-tools/cmd/verify-timeout-baseline/README.md) | 硬编码超时反模式基线原子 | 扫描非测试 Go 与 JS/TS 裸写硬编码超时字面量（`AP-01`）并输出跨栈定制引导 |
| [verify-test-system](.dev-tools/cmd/verify-test-system/README.md) | 测试体系元自检原子 | 全量技术栈无关硬规范（含单文件上限与上游存量棘轮、`CI-01`/`CI-02`、`GIT-01/02`、文档与洁净度） |
| [verify-isolation](.dev-tools/cmd/verify-isolation/README.md) | 底座自隔离与进程树自检原子 | 并发隔离、目录锁/端口冲突拒绝、参数优先级、孙进程清零与工作区零污染 |
| [verify-testdata](.dev-tools/cmd/verify-testdata/README.md) | 测试数据基线与端到端验收原子 | 造数目录核验、确定性字节指纹、`--append` 防重保旧、路径守卫与安全回收 |
| [verify-repro-build](.dev-tools/cmd/verify-repro-build/README.md) | 可复现构建验收原子 | 双独立临时目录与缓存下的逐字节 SHA-256 一致核验与工作区零污染 |
| [verify-benchmark](.dev-tools/cmd/verify-benchmark/README.md) | 性能基准验收原子 | 预热加多轮采样的中位数/P95 绝对阈值与基线回归双重门禁 |
| [verify-build-cache](.dev-tools/cmd/verify-build-cache/README.md) | 云端构建缓存互通门禁原子（已实装） | 校验 Windows 云端预热流与发版流共享多层缓存键、覆盖全依赖指纹且零垃圾目录 |

### 五、按仓定制占位入口（`verify-placeholders`）

下列 7 颗占位入口按纯原生 C++/Qt + Rust 桌面应用形态保留（`verify-build-cache` 已实装摘牌），接入 `verify-instances-local`，待后续业务改造阶段逐步实装摘牌：

| 占位入口 | 对应主题 | 处理方式 |
| --- | --- | --- |
| [verify-functional](.dev-tools/cmd/verify-functional/README.md) | 功能正确性验证 | 后续补齐 FastWindow 双模式与图片动作协议回归实测后摘牌 |
| [verify-service-auth](.dev-tools/cmd/verify-service-auth/README.md) | 服务启动与鉴权访问隔离 | 后续补齐宿主控制通道与 MCP 本地 IPC 鉴权隔离验收后摘牌 |
| [verify-data-migration](.dev-tools/cmd/verify-data-migration/README.md) | 数据迁移与故障恢复安全 | 后续补齐便携数据与配置演进兼容验收后摘牌 |
| [verify-subprocess-safety](.dev-tools/cmd/verify-subprocess-safety/README.md) | 子进程限流与进程树安全终止 | 后续补齐 OCR/MCP/Crashpad 子进程树回收验收后摘牌 |
| [verify-security-policy](.dev-tools/cmd/verify-security-policy/README.md) | 安全策略判定验证 | 后续补齐路径守卫与凭据防泄露策略验收后摘牌 |
| [verify-path-centralization](.dev-tools/cmd/verify-path-centralization/README.md) | 路径与文件名函数化归口 | 后续收敛新增适配层路径入口并加静态门禁后摘牌 |
| [verify-visual-tokens](.dev-tools/cmd/verify-visual-tokens/README.md) | 视觉色号与间距设计令牌化 | 后续为新增桌面 UI 组件补齐设计令牌约束后摘牌 |

## 发布（Release）

- **FastWindow 云端商店发布（纯手动触发）**：通过 `.github/workflows/release.yml` 手动触发（默认开启 `dry_run=true` 预演，底层复用 `eucli-projects/fast-window-release-workflows/.github/workflows/release-fw-app.yml@main`），零本机私有发布 CLI 依赖；并配有 `.github/workflows/build-windows-cache.yml` 与共享复合动作 `.github/actions/setup-snow-shot-windows` 实现 L1-L6 多层云端编译缓存跨流互通。
