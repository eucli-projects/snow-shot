package toolutil

import (
	"os"
	"path/filepath"
	"testing"
)

func TestDiscoverSubmodulePaths(t *testing.T) {
	dir := t.TempDir()
	if got := DiscoverSubmodulePaths(dir); len(got) != 0 {
		t.Fatalf("expected empty map without .gitmodules, got %v", got)
	}

	content := `[submodule "ocr"]
	path = snow-crates/crates/simd-paddle-ocr-rs
	url = https://example.com/ocr.git
[submodule "draw"]
	path = "snow-draw-engine"
	branch = main
# path = ignored/comment
`
	if err := os.WriteFile(filepath.Join(dir, ".gitmodules"), []byte(content), 0o600); err != nil {
		t.Fatal(err)
	}
	subs := DiscoverSubmodulePaths(dir)
	if len(subs) != 2 {
		t.Fatalf("expected 2 submodules, got %v", subs)
	}
	if !IsInsideSubmodule("snow-crates/crates/simd-paddle-ocr-rs", subs) {
		t.Fatal("expected exact submodule root to match")
	}
	if !IsInsideSubmodule("snow-draw-engine/crates/core/Cargo.toml", subs) {
		t.Fatal("expected nested submodule file to match")
	}
	if IsInsideSubmodule("snow-draw-engine-extra/file.rs", subs) {
		t.Fatal("expected sibling prefix directory not to match")
	}
}
