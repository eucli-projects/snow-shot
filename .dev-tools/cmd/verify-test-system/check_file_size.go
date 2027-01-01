package main

import (
	"bytes"
	"encoding/json"
	"fmt"
	"io/fs"
	"os"
	"path/filepath"
	"sort"
	"strings"

	"eucli-test-base-devtools/common/toolutil"
)

const (
	maxProdFileLines        = 1000
	maxTestFileLines        = 1500
	legacySizeBaselineRel   = ".dev-tools/legacy-size-baseline.json"
	supportedBaselineSchema = 1
)

type legacySizeBaseline struct {
	SchemaVersion  int            `json:"schemaVersion"`
	UpstreamCommit string         `json:"upstreamCommit,omitempty"`
	Files          map[string]int `json:"files"`
}

var sizeCheckSkipDirs = map[string]bool{
	".git":                 true,
	"node_modules":         true,
	"vendor":               true,
	"target":               true,
	"dist":                 true,
	"build":                true,
	"out":                  true,
	"coverage":             true,
	".tmp":                 true,
	".dev-workspace":       true,
	"release-raw-artifact": true,
	"__pycache__":          true,
	".venv":                true,
	"venv":                 true,
	".next":                true,
	".nuxt":                true,
	".cache":               true,
	"testdata":             true,
}

var sizeCheckNonCodeExts = map[string]bool{
	".md": true, ".txt": true, ".rst": true, ".adoc": true,
	".json": true, ".jsonc": true, ".jsonl": true,
	".yaml": true, ".yml": true, ".toml": true, ".xml": true, ".ini": true, ".cfg": true,
	".csv": true, ".tsv": true, ".svg": true, ".lock": true, ".sum": true, ".log": true,
	".png": true, ".jpg": true, ".jpeg": true, ".gif": true, ".webp": true, ".ico": true, ".bmp": true,
	".pdf": true, ".zip": true, ".gz": true, ".tar": true, ".7z": true, ".rar": true,
	".exe": true, ".dll": true, ".so": true, ".dylib": true, ".wasm": true, ".bin": true,
	".ttf": true, ".otf": true, ".woff": true, ".woff2": true,
	".mp3": true, ".mp4": true, ".wav": true, ".ogg": true, ".webm": true,
	".map": true, ".snap": true, ".patch": true, ".diff": true,
}

var sizeCheckNonCodeNames = map[string]bool{
	"license": true, "license.md": true, "license.txt": true,
	"notice": true, "copying": true,
	"pnpm-lock.yaml": true, "package-lock.json": true, "yarn.lock": true,
	"cargo.lock": true, "go.sum": true, "uv.lock": true, "poetry.lock": true, "pubspec.lock": true,
	".gitignore": true, ".gitattributes": true, ".editorconfig": true,
	".dockerignore": true, ".npmrc": true, ".prettierignore": true,
}

func checkFileSizeLimits(absRoot string) []toolutil.Finding {
	baseline, baselineFindings := loadLegacySizeBaseline(absRoot)
	var findings []toolutil.Finding
	findings = append(findings, baselineFindings...)

	submodules := toolutil.DiscoverSubmodulePaths(absRoot)
	seenLegacy := make(map[string]bool, len(baseline))

	_ = filepath.WalkDir(absRoot, func(p string, d fs.DirEntry, walkErr error) error {
		if walkErr != nil {
			return walkErr
		}
		if d.IsDir() {
			if p != absRoot && shouldSkipSizeDir(absRoot, p, d.Name(), submodules) {
				return filepath.SkipDir
			}
			return nil
		}
		if f, hit := inspectSingleFileSize(absRoot, p, d.Name(), baseline, seenLegacy); hit {
			findings = append(findings, f)
		}
		return nil
	})

	findings = append(findings, checkMissingLegacyEntries(baseline, seenLegacy)...)
	return findings
}

func shouldSkipSizeDir(absRoot, absDir, name string, submodules map[string]bool) bool {
	if sizeCheckSkipDirs[name] {
		return true
	}
	rel, err := filepath.Rel(absRoot, absDir)
	if err != nil {
		return false
	}
	return toolutil.IsInsideSubmodule(filepath.ToSlash(rel), submodules)
}

func loadLegacySizeBaseline(absRoot string) (map[string]int, []toolutil.Finding) {
	path := filepath.Join(absRoot, filepath.FromSlash(legacySizeBaselineRel))
	raw, err := os.ReadFile(path)
	if err != nil {
		if os.IsNotExist(err) {
			return nil, nil
		}
		return nil, []toolutil.Finding{{
			RuleID:  "SIZE-01",
			File:    legacySizeBaselineRel,
			Message: "读取上游存量行数棘轮清单失败: " + err.Error(),
			FixHint: "检查文件权限或移除无效的棘轮清单",
		}}
	}

	var parsed legacySizeBaseline
	if uerr := json.Unmarshal(raw, &parsed); uerr != nil {
		return nil, []toolutil.Finding{{
			RuleID:  "SIZE-01",
			File:    legacySizeBaselineRel,
			Message: "上游存量行数棘轮清单 JSON 解析失败: " + uerr.Error(),
			FixHint: "修正 JSON 语法并确保 schemaVersion 为 1",
		}}
	}
	if parsed.SchemaVersion != supportedBaselineSchema {
		return nil, []toolutil.Finding{{
			RuleID:  "SIZE-01",
			File:    legacySizeBaselineRel,
			Message: fmt.Sprintf("上游存量行数棘轮清单不支持的 schemaVersion: %d", parsed.SchemaVersion),
			FixHint: "将 schemaVersion 设为 1",
		}}
	}

	var findings []toolutil.Finding
	clean := make(map[string]int, len(parsed.Files))
	for rel, limit := range parsed.Files {
		norm := strings.TrimPrefix(filepath.ToSlash(rel), "./")
		if strings.HasPrefix(norm, ".dev-tools/") || norm == ".dev-tools" {
			findings = append(findings, toolutil.Finding{
				RuleID:  "SIZE-01",
				File:    legacySizeBaselineRel,
				Message: "严禁将 .dev-tools 治理代码加入存量超长文件棘轮清单: " + norm,
				FixHint: "重构该治理文件至 1000 行以内并从棘轮清单中删除",
			})
			continue
		}
		if limit <= 0 {
			findings = append(findings, toolutil.Finding{
				RuleID:  "SIZE-01",
				File:    legacySizeBaselineRel,
				Message: fmt.Sprintf("棘轮清单条目 %s 的行数上限非法 (%d)", norm, limit),
				FixHint: "删除非法条目或填写正整数上限",
			})
			continue
		}
		clean[norm] = limit
	}
	return clean, findings
}

func checkMissingLegacyEntries(baseline map[string]int, seen map[string]bool) []toolutil.Finding {
	if len(baseline) == 0 {
		return nil
	}
	var missing []string
	for rel := range baseline {
		if !seen[rel] {
			missing = append(missing, rel)
		}
	}
	sort.Strings(missing)
	findings := make([]toolutil.Finding, 0, len(missing))
	for _, rel := range missing {
		findings = append(findings, toolutil.Finding{
			RuleID:  "SIZE-01",
			File:    legacySizeBaselineRel,
			Message: "棘轮清单中的上游存量文件已不存在或不再适用: " + rel,
			FixHint: "从 " + legacySizeBaselineRel + " 移除该过期条目，保持棘轮只减不增",
		})
	}
	return findings
}

func inspectSingleFileSize(absRoot, path, name string, baseline map[string]int, seenLegacy map[string]bool) (toolutil.Finding, bool) {
	if shouldSkipFileSizeCheck(name) {
		return toolutil.Finding{}, false
	}
	rel, err := filepath.Rel(absRoot, path)
	if err != nil {
		return toolutil.Finding{}, false
	}
	rel = filepath.ToSlash(rel)
	raw, err := os.ReadFile(path)
	if err != nil || len(raw) == 0 || isBinaryPayload(raw) || isGeneratedSource(raw) || isQtLinguistXML(name, raw) {
		return toolutil.Finding{}, false
	}
	lines := countTextLines(raw)
	limit := maxProdFileLines
	kind := "生产代码"
	if isTestSourcePath(rel) {
		limit = maxTestFileLines
		kind = "测试代码"
	}

	if frozenLimit, isLegacy := baseline[rel]; isLegacy {
		seenLegacy[rel] = true
		return evaluateLegacyRatchet(rel, kind, lines, limit, frozenLimit)
	}

	if lines <= limit {
		return toolutil.Finding{}, false
	}
	return toolutil.Finding{
		RuleID:  "SIZE-01",
		File:    rel,
		Line:    lines,
		Message: fmt.Sprintf("%s单文件行数超限（%d 行 > 上限 %d 行）", kind, lines, limit),
		FixHint: fmt.Sprintf("按职责拆分为多个高内聚小模块，将单文件控制在 %d 行以内", limit),
	}, true
}

func evaluateLegacyRatchet(rel, kind string, lines, stdLimit, frozenLimit int) (toolutil.Finding, bool) {
	if lines <= stdLimit {
		return toolutil.Finding{
			RuleID:  "SIZE-01",
			File:    legacySizeBaselineRel,
			Line:    lines,
			Message: fmt.Sprintf("存量文件 %s 已降至标准上限以内（%d <= %d 行），请清理过期棘轮条目", rel, lines, stdLimit),
			FixHint: "从 " + legacySizeBaselineRel + " 删除该条目，巩固拆分成果",
		}, true
	}
	if lines > frozenLimit {
		return toolutil.Finding{
			RuleID:  "SIZE-01",
			File:    rel,
			Line:    lines,
			Message: fmt.Sprintf("%s存量文件超出冻结棘轮上限（%d 行 > 冻结基线 %d 行，严禁继续膨胀）", kind, lines, frozenLimit),
			FixHint: fmt.Sprintf("将新增逻辑拆出到独立小模块，使该文件行数不超过 %d 行（或彻底拆至 %d 行以内）", frozenLimit, stdLimit),
		}, true
	}
	return toolutil.Finding{}, false
}

func isQtLinguistXML(name string, raw []byte) bool {
	if !strings.EqualFold(filepath.Ext(name), ".ts") {
		return false
	}
	sample := raw
	if len(sample) > 512 {
		sample = sample[:512]
	}
	head := string(sample)
	return strings.Contains(head, "<!DOCTYPE TS>") || strings.Contains(head, "<TS ")
}

func shouldSkipFileSizeCheck(name string) bool {
	lower := strings.ToLower(name)
	if sizeCheckNonCodeNames[lower] {
		return true
	}
	if strings.HasSuffix(lower, ".min.js") || strings.HasSuffix(lower, ".min.css") {
		return true
	}
	ext := strings.ToLower(filepath.Ext(lower))
	return sizeCheckNonCodeExts[ext]
}

func isBinaryPayload(raw []byte) bool {
	sample := raw
	if len(sample) > 8192 {
		sample = sample[:8192]
	}
	return bytes.IndexByte(sample, 0) >= 0
}

func isGeneratedSource(raw []byte) bool {
	limit := len(raw)
	if limit > 2048 {
		limit = 2048
	}
	head := strings.ReplaceAll(string(raw[:limit]), "\r\n", "\n")
	lines := strings.Split(head, "\n")
	if len(lines) > 15 {
		lines = lines[:15]
	}
	for _, line := range lines {
		lower := strings.ToLower(line)
		if (strings.Contains(lower, "code generated") && strings.Contains(lower, "do not edit")) ||
			strings.Contains(lower, "@generated") ||
			strings.Contains(lower, "auto-generated") ||
			strings.Contains(lower, "autogenerated") {
			return true
		}
	}
	return false
}

func countTextLines(raw []byte) int {
	if len(raw) == 0 {
		return 0
	}
	n := bytes.Count(raw, []byte{'\n'})
	if raw[len(raw)-1] != '\n' {
		n++
	}
	return n
}

func isTestSourcePath(relSlash string) bool {
	parts := strings.Split(relSlash, "/")
	for _, seg := range parts[:len(parts)-1] {
		lower := strings.ToLower(seg)
		if lower == "tests" || lower == "test" || lower == "__tests__" {
			return true
		}
	}
	base := parts[len(parts)-1]
	lower := strings.ToLower(base)
	if strings.HasPrefix(lower, "test_") ||
		strings.Contains(lower, "_test.") ||
		strings.Contains(lower, ".test.") ||
		strings.Contains(lower, ".spec.") ||
		strings.Contains(lower, "_spec.") {
		return true
	}
	stem := strings.TrimSuffix(base, filepath.Ext(base))
	return strings.HasSuffix(stem, "Test") || strings.HasSuffix(stem, "Spec")
}
