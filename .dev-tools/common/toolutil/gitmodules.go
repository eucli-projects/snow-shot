package toolutil

import (
	"os"
	"path"
	"path/filepath"
	"strings"
)

// DiscoverSubmodulePaths parses the repository root .gitmodules file and returns
// normalized slash-separated relative submodule paths (e.g. "snow-draw-engine").
// Missing .gitmodules files yield an empty map.
func DiscoverSubmodulePaths(absRoot string) map[string]bool {
	out := make(map[string]bool)
	raw, err := os.ReadFile(filepath.Join(absRoot, ".gitmodules"))
	if err != nil {
		return out
	}
	for _, line := range strings.Split(strings.ReplaceAll(string(raw), "\r\n", "\n"), "\n") {
		trimmed := strings.TrimSpace(line)
		if trimmed == "" || strings.HasPrefix(trimmed, "#") || strings.HasPrefix(trimmed, ";") {
			continue
		}
		k, v, ok := strings.Cut(trimmed, "=")
		if !ok || strings.TrimSpace(k) != "path" {
			continue
		}
		rel := strings.Trim(strings.TrimSpace(v), `"'`)
		rel = path.Clean(strings.ReplaceAll(rel, "\\", "/"))
		rel = strings.TrimPrefix(rel, "./")
		if rel != "" && rel != "." && !strings.HasPrefix(rel, "..") {
			out[rel] = true
		}
	}
	return out
}

// IsInsideSubmodule reports whether a slash-separated relative path is a submodule
// root directory or resides beneath any discovered submodule path.
func IsInsideSubmodule(relSlash string, submodules map[string]bool) bool {
	if len(submodules) == 0 {
		return false
	}
	norm := strings.TrimPrefix(path.Clean(strings.ReplaceAll(relSlash, "\\", "/")), "./")
	for sub := range submodules {
		if norm == sub || strings.HasPrefix(norm, sub+"/") {
			return true
		}
	}
	return false
}
