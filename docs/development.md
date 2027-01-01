> 归属：[仓库总入口](../README.md) · [文档总索引](README.md)

# 开发、构建与编码规范

Snow Shot 使用 **C++20 / Qt 6.12 LTS** 构建桌面界面，使用 **Rust（Edition 2024）** 构建原生截图、录屏、OCR、MCP 等底层服务，并在本仓叠加了纯 Go 跨栈测试与治理底座（见 [测试与治理底座指南](testing.md)）。

## 项目结构与多协议边界

| 目录 | 职责 | 协议 |
| --- | --- | --- |
| `snow_shot/` | 主应用（`src/{app,image,network,platform,presentation,storage}`、`tests/`、`resources/`、`i18n/`） | GPL-3.0-or-later |
| `snow_image/`、`snow-crates/`、`snow_rust_ffi/` | 图像编解码、Rust 工作区与 C FFI 静态库 | GPL-3.0-or-later |
| `ant_design_qt/`、`snow_memory/` | Qt 组件库与内存辅助库 | Apache-2.0（`snow_memory` 随仓声明） |
| `snow-draw-engine/`、`snow_draw_qt/` | 绘图引擎 Rust 子模块与 Qt 画布子模块 | Apache-2.0 |
| `snow-crates/crates/simd-paddle-ocr-rs/` | 本地 OCR 推理子模块（独立 nightly 工具链与锁文件） | Apache-2.0 |
| `snow_shot/rust/snow-shot-updater/`、`snow_shot/rust/snow-shot-mcp/` | 更新器子模块与 MCP stdio 桥接 | GPL-3.0-only |
| `.dev-tools/` | 与产品源码物理隔离的纯 Go 测试与治理底座 | 随仓维护 |

> 协议纪律：新增或改动代码须遵循各目录原有许可边界；新增第三方依赖后须运行 `scripts/collect-third-party-licenses.ps1` 并同步更新对应 `THIRD_PARTY_NOTICES.md`。`SNOW_APPS_API_BASE_URL` 按 preset 注入，严禁硬编码端点或凭据。

## 获取源码与子模块

```sh
git clone --recurse-submodules https://github.com/eucli-projects/snow-shot.git
cd snow-shot
# 已有检出目录初始化子模块：
git submodule update --init --recursive
```

## Windows 构建

工具链要求：Visual Studio 2026（MSVC 14.51+）、CMake 4.2+、Rust 1.97.1+ 及仓库托管的 vcpkg / 静态 Qt 6.12 LTS（详见 `scripts/build-toolchain.json` 与 `scripts/qt-toolchain.json`）。

```powershell
./scripts/bootstrap.ps1
./scripts/build.ps1 -Preset windows-msvc-debug -Target snow_shot
./scripts/run-snow-shot.ps1
```

- 常用预设：`windows-msvc-debug`、`windows-msvc-performance`、`snow-shot-msvc-release`、`snow-shot-msvc-fast`。
- 性能基准必须使用 Release 模式的 `windows-msvc-performance`（不可使用 Debug、release 或 fast 预设）。
- Windows ARM64 构建与打包见 [docs-windows-arm64-build.md](../docs-windows-arm64-build.md)。
- macOS（15+）构建与打包见 [docs-macos-build.md](../docs-macos-build.md)。

## 聚焦测试与格式检查

- **聚焦运行原则**：业务代码改动后优先仅运行覆盖本次改动的测试目标，除非明确需要全量验收否则避免盲跑庞大全量 CTest 或全量 Cargo Workspace 测试：
  - C++ 定向测试：`ctest --preset test-windows-msvc-debug -R '<related-test-regex>' --output-on-failure`
  - Rust 定向测试：在 `snow-crates/` 下运行 `cargo test -p <crate>`（可加 `-- <test_name>`）
  - 格式与 Lint：`scripts/check-cpp-format.ps1 [-Fix]`、`scripts/check-rust.ps1 [-Fix]`（或 CMake 目标 `snow-format`、`snow-lint`）。
- **仓库级治理与统一验证**：通过根目录 `eucli-run.json` 调度，日常快检运行 `go -C .dev-tools run ./cmd/run-actions --root .. verify-fast`（详见 [测试与治理底座指南](testing.md)）。

## 编码风格与国际化约定

- **C++**：遵循 `.clang-format`（LLVM 风格、4 空格、100 列、严告警；开启 `SNOW_APPS_ENABLE_CLANG_TIDY=ON` 时强制 `.clang-tidy`）；头文件全小写无分隔符，`snow_shot::presentation` 命名空间，`PascalCase` 类名与 `camelCase` 函数名（`ant_design_qt` 沿用 `snake_case` 文件名）。
- **Rust**：Edition 2024，`rustfmt.toml`（100 列），`cargo clippy -D warnings` 须通过；crate 命名采用 `snow-*`。
- **库接口演化**：仓内自研库与 FFI 接口面向本应用演进，替换接口时同步迁移仓内全部调用方与测试并移除旧入口，不保留无需求支撑的空兼容层。
- **国际化（i18n）**：
  - 源语言为 `en_US`，全部用户可见文案必须以英文经 Qt 翻译 API（`tr()`、`QCoreApplication::translate()`、`QT_TRANSLATE_NOOP` 等）包装，禁止在 C++ 中硬编码中文；
  - 稳定 ID、配置键、对象名与协议值一律使用 `QStringLiteral`，禁止混用翻译展示文作稳定身份；
  - 增改文案后使用应用级目标 `snow_shot_update_translations`（或 `ant_design_qt_update_translations`）提取并补全全部语言目录（无 `type="unfinished"`），并在 `QEvent::LanguageChange` 时重译缓存文本（目录结构见 [snow_shot/i18n/README.md](../snow_shot/i18n/README.md)）。

## 子模块维护要点

- **绘图子模块（`snow-draw-engine` + `snow_draw_qt`）**：共享 C API 变动时须双向同步提交并用 `snow-draw-engine-c` 的 `abi::layout_tests` 与 `snow-canvas-abi-layout-tests` 双端核验。
- **OCR 子模块（`snow-crates/crates/simd-paddle-ocr-rs`）**：独立于 `snow-crates` workspace，保留独立 nightly 工具链与锁文件，改动前需先在子模块内切出分支。
- **更新器子模块（`snow_shot/rust/snow-shot-updater`）**：独立 Cargo workspace 与锁文件，内置独立 `snow-diagnostics` 钩子副本。

## 打包与发布

- **FastWindow 商店发布**：由 `.github/workflows/release.yml` 纯手动触发，经 `eucli-projects/fast-window-release-workflows` 完成商店包校验、Release 上传与中心索引原子更新；版本号以根 `release.json` 为商店事实源并与 `CMakeLists.txt` 的 `SNOW_SHOT_VERSION` 通过 `version-check` 强绑定一致。
- **上游原生打包参考**：[docs/snow-shot-releases.md](snow-shot-releases.md)、[docs/snow-shot-msix.md](snow-shot-msix.md)、[docs-macos-build.md](../docs-macos-build.md)、[docs-windows-arm64-build.md](../docs-windows-arm64-build.md)。
