> 归属：[仓库总入口](../../../README.md) · [开发工具总索引](../../README.md)

# `verify-build-cache`（已实装摘牌）

校验本仓云端 Windows 重编译与发布工作流（`.github/workflows/build-windows-cache.yml` 与 `.github/workflows/release.yml`）均复用共享复合动作 `.github/actions/setup-snow-shot-windows/action.yml`，且满足：
- 缓存键不含 `github.job` / `github.workflow`（确保预热流与发版流 100% 互通）；
- 覆盖全部关键依赖清单与锁文件指纹（`vcpkg.json`、`qt-toolchain.json`、`static-qt-features.json`、`snow-shot-ocr-asset-manifest.json`、全仓 `Cargo.lock`）；
- 严禁将 `vcpkg/downloads` 或 `vcpkg/buildtrees` 等非复用临时目录纳入缓存。
