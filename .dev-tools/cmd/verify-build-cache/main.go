package main

import (
	"encoding/json"
	"errors"
	"flag"
	"fmt"
	"io"
	"os"
	"path/filepath"
	"strings"

	"eucli-test-base-devtools/common/toolutil"
)

const (
	setupActionRel    = ".github/actions/setup-snow-shot-windows/action.yml"
	releaseWfRel      = ".github/workflows/release.yml"
	cacheBuildWfRel   = ".github/workflows/build-windows-cache.yml"
	sharedActionToken = "./.github/actions/setup-snow-shot-windows"
)

type cacheAuditReport struct {
	Name     string             `json:"name"`
	Passed   bool               `json:"passed"`
	Checked  []string           `json:"checked"`
	Findings []toolutil.Finding `json:"findings,omitempty"`
}

func main() {
	os.Exit(run(os.Args[1:], os.Stdout, os.Stderr))
}

func run(args []string, stdout, stderr io.Writer) int {
	if stdout == nil {
		stdout = io.Discard
	}
	if stderr == nil {
		stderr = io.Discard
	}

	fs := flag.NewFlagSet("verify-build-cache", flag.ContinueOnError)
	fs.SetOutput(stderr)
	root := fs.String("root", ".", "目标仓库根目录")
	asJSON := fs.Bool("json", false, "以结构化 JSON 输出检查结果")
	fs.Usage = func() {}

	if err := fs.Parse(args); err != nil {
		if errors.Is(err, flag.ErrHelp) {
			_, _ = fmt.Fprintf(stdout, "用法: verify-build-cache [--root <DIR>] [--json] [--help]\n\n校验云端重编译与发布工作流共享多层缓存配置、无 job 名污染且排除临时垃圾目录。\n")
			return 0
		}
		return 2
	}
	if fs.NArg() > 0 {
		_, _ = fmt.Fprintf(stderr, "[verify-build-cache] 不支持额外位置参数: %s\n", strings.Join(fs.Args(), " "))
		return 2
	}

	absRoot, err := toolutil.ResolveExistingDir(*root)
	if err != nil {
		_, _ = fmt.Fprintf(stderr, "[verify-build-cache] %v\n", err)
		return 2
	}

	checked, findings := auditBuildCacheConfig(absRoot)
	if *asJSON {
		return emitJSON(checked, findings, stdout, stderr)
	}
	if len(findings) > 0 {
		for _, f := range findings {
			_, _ = fmt.Fprintf(stderr, "%s\n", f.String())
		}
		_, _ = fmt.Fprintf(stderr, "[verify-build-cache] FAIL (%d findings)\n", len(findings))
		return 1
	}
	_, _ = fmt.Fprintf(stdout, "[verify-build-cache] PASS (checked=%d: %s)\n", len(checked), strings.Join(checked, ", "))
	return 0
}

func emitJSON(checked []string, findings []toolutil.Finding, stdout, stderr io.Writer) int {
	if checked == nil {
		checked = []string{}
	}
	rep := cacheAuditReport{
		Name:     "verify-build-cache",
		Passed:   len(findings) == 0,
		Checked:  checked,
		Findings: findings,
	}
	enc := json.NewEncoder(stdout)
	enc.SetIndent("", "  ")
	enc.SetEscapeHTML(false)
	if err := enc.Encode(rep); err != nil {
		_, _ = fmt.Fprintf(stderr, "[verify-build-cache] 编码 JSON 失败: %v\n", err)
		return 1
	}
	if !rep.Passed {
		return 1
	}
	return 0
}

func auditBuildCacheConfig(absRoot string) ([]string, []toolutil.Finding) {
	checked := []string{setupActionRel, releaseWfRel, cacheBuildWfRel}
	var findings []toolutil.Finding

	actionRaw, err := os.ReadFile(filepath.Join(absRoot, filepath.FromSlash(setupActionRel)))
	if err != nil {
		findings = append(findings, toolutil.Finding{
			RuleID:  "CACHE-01",
			File:    setupActionRel,
			Message: "缺少共享云端构建缓存复合动作: " + setupActionRel,
			FixHint: "通过共享 Composite Action 收口多层云端缓存键与恢复逻辑",
		})
	} else {
		findings = append(findings, inspectSharedCacheAction(string(actionRaw))...)
	}

	for _, wfRel := range []string{releaseWfRel, cacheBuildWfRel} {
		raw, rerr := os.ReadFile(filepath.Join(absRoot, filepath.FromSlash(wfRel)))
		if rerr != nil {
			findings = append(findings, toolutil.Finding{
				RuleID:  "CACHE-02",
				File:    wfRel,
				Message: "缺少云端编译或发布工作流: " + wfRel,
				FixHint: "补齐该工作流并复用共享构建缓存动作",
			})
			continue
		}
		findings = append(findings, inspectWorkflowCacheReuse(wfRel, string(raw))...)
	}
	toolutil.SortFindings(findings)
	return checked, findings
}

func inspectSharedCacheAction(raw string) []toolutil.Finding {
	text := strings.ReplaceAll(raw, "\r\n", "\n")
	var findings []toolutil.Finding

	if strings.Contains(text, "github.job") || strings.Contains(text, "github.workflow") {
		findings = append(findings, toolutil.Finding{
			RuleID:  "CACHE-03",
			File:    setupActionRel,
			Message: "共享缓存动作中禁止将 github.job 或 github.workflow 混入缓存键",
			FixHint: "移除 job/workflow 名，确保预热流与发布流 100% 命中同一套云端缓存",
		})
	}

	requiredInputs := []struct {
		token string
		desc  string
	}{
		{"vcpkg.json", "vcpkg 清单哈希"},
		{"cmake/vcpkg-overlay-triplets-fast/**", "快速模式 vcpkg triplet 哈希"},
		{"scripts/qt-toolchain.json", "静态 Qt 版本哈希"},
		{"scripts/static-qt-features.json", "静态 Qt 特性哈希"},
		{"snow_shot/packaging/snow-shot-ocr-asset-manifest.json", "OCR 资产清单哈希"},
		{"cmake/FetchSnowShotQrModels.cmake", "QR 模型清单哈希"},
		{"**/Cargo.lock", "全仓 Cargo.lock 哈希"},
	}
	for _, req := range requiredInputs {
		if !strings.Contains(text, req.token) {
			findings = append(findings, toolutil.Finding{
				RuleID:  "CACHE-04",
				File:    setupActionRel,
				Message: "缓存键未覆盖关键依赖指纹: " + req.token + "（" + req.desc + "）",
				FixHint: "在对应缓存层的 hashFiles(...) 中补齐 " + req.token,
			})
		}
	}

	if strings.Contains(text, "dtolnay/rust-toolchain@stable") {
		findings = append(findings, toolutil.Finding{
			RuleID:  "CACHE-06",
			File:    setupActionRel,
			Message: "禁止在云端发布动作中使用浮动 dtolnay/rust-toolchain@stable（上游 -D warnings 会随新版 Rust 漂移并破坏增量缓存）",
			FixHint: "改用固定版本的 Rust 工具链（并在宿主机已满足同版本时直接复用）",
		})
	}

	for _, forbiddenPath := range []string{".tools/vcpkg/downloads", ".tools/vcpkg/buildtrees"} {
		if strings.Contains(text, forbiddenPath) {
			findings = append(findings, toolutil.Finding{
				RuleID:  "CACHE-05",
				File:    setupActionRel,
				Message: "严禁将非复用临时垃圾目录纳入缓存路径: " + forbiddenPath,
				FixHint: "在缓存保存前清理 downloads/buildtrees/packages 目录",
			})
		}
	}
	return findings
}

func inspectWorkflowCacheReuse(wfRel, raw string) []toolutil.Finding {
	text := strings.ReplaceAll(raw, "\r\n", "\n")
	var findings []toolutil.Finding
	if !strings.Contains(text, sharedActionToken) {
		findings = append(findings, toolutil.Finding{
			RuleID:  "CACHE-02",
			File:    wfRel,
			Message: "工作流未复用共享云端构建缓存动作 " + sharedActionToken,
			FixHint: "通过 uses: " + sharedActionToken + " 共享同一套缓存键，避免跨流缓存脱靶",
		})
	}
	if strings.Contains(text, "actions/cache/save") && (strings.Contains(text, "key: ${{ github.job") || strings.Contains(text, "key: ${{ github.workflow")) {
		findings = append(findings, toolutil.Finding{
			RuleID:  "CACHE-03",
			File:    wfRel,
			Message: "工作流保存缓存的 key 混入了 job 或 workflow 名称",
			FixHint: "复用共享动作输出的 outputs.*-cache-key，禁止混入 job/workflow 名",
		})
	}
	return findings
}
