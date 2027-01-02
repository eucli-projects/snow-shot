package main

import (
	"bytes"
	"encoding/json"
	"os"
	"path/filepath"
	"strings"
	"testing"
)

func writeFile(t *testing.T, root, rel, content string) {
	t.Helper()
	p := filepath.Join(root, filepath.FromSlash(rel))
	if err := os.MkdirAll(filepath.Dir(p), 0o755); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(p, []byte(content), 0o644); err != nil {
		t.Fatal(err)
	}
}

func seedValidCacheRepo(t *testing.T) string {
	t.Helper()
	root := t.TempDir()
	writeFile(t, root, setupActionRel, `name: Setup
runs:
  using: composite
  steps:
    - run: echo "${{ hashFiles('vcpkg.json', 'cmake/vcpkg-overlay-triplets-fast/**', 'scripts/qt-toolchain.json', 'scripts/static-qt-features.json', 'snow_shot/packaging/snow-shot-ocr-asset-manifest.json', 'cmake/FetchSnowShotQrModels.cmake', '**/Cargo.lock') }}"
`)
	wf := "jobs:\n  build:\n    steps:\n      - uses: ./.github/actions/setup-snow-shot-windows\n"
	writeFile(t, root, releaseWfRel, wf)
	writeFile(t, root, cacheBuildWfRel, wf)
	return root
}

func TestVerifyBuildCachePassesOnSelfAndValidRepo(t *testing.T) {
	for _, dir := range []string{seedValidCacheRepo(t), "../../.."} {
		var stdout, stderr bytes.Buffer
		if code := run([]string{"--root", dir}, &stdout, &stderr); code != 0 {
			t.Fatalf("expected exit 0 for %s, got %d (stderr=%q)", dir, code, stderr.String())
		}
		if !strings.Contains(stdout.String(), "[verify-build-cache] PASS") {
			t.Fatalf("unexpected stdout: %s", stdout.String())
		}

		stdout.Reset()
		stderr.Reset()
		if code := run([]string{"--root", dir, "--json"}, &stdout, &stderr); code != 0 {
			t.Fatalf("expected --json exit 0 for %s, got %d", dir, code)
		}
		var rep cacheAuditReport
		if err := json.Unmarshal(stdout.Bytes(), &rep); err != nil {
			t.Fatalf("invalid json: %v", err)
		}
		if !rep.Passed || len(rep.Findings) != 0 {
			t.Fatalf("expected passed report, got %+v", rep)
		}
	}
}

func TestVerifyBuildCacheRejectsViolations(t *testing.T) {
	t.Run("rejects-job-name-in-cache-key", func(t *testing.T) {
		root := seedValidCacheRepo(t)
		writeFile(t, root, setupActionRel, `name: Setup
runs:
  using: composite
  steps:
    - run: echo "${{ github.job }}-${{ hashFiles('vcpkg.json', 'cmake/vcpkg-overlay-triplets-fast/**', 'scripts/qt-toolchain.json', 'scripts/static-qt-features.json', 'snow_shot/packaging/snow-shot-ocr-asset-manifest.json', 'cmake/FetchSnowShotQrModels.cmake', '**/Cargo.lock') }}"
`)
		var stdout, stderr bytes.Buffer
		if code := run([]string{"--root", root}, &stdout, &stderr); code != 1 {
			t.Fatalf("expected exit 1, got %d", code)
		}
		if !strings.Contains(stderr.String(), "[CACHE-03]") {
			t.Fatalf("expected CACHE-03, got: %s", stderr.String())
		}
	})

	t.Run("rejects-missing-lock-hash", func(t *testing.T) {
		root := seedValidCacheRepo(t)
		writeFile(t, root, setupActionRel, `name: Setup
runs:
  using: composite
  steps:
    - run: echo "${{ hashFiles('vcpkg.json') }}"
`)
		var stdout, stderr bytes.Buffer
		if code := run([]string{"--root", root}, &stdout, &stderr); code != 1 {
			t.Fatalf("expected exit 1, got %d", code)
		}
		if !strings.Contains(stderr.String(), "[CACHE-04]") {
			t.Fatalf("expected CACHE-04, got: %s", stderr.String())
		}
	})

	t.Run("rejects-floating-rust-stable", func(t *testing.T) {
		root := seedValidCacheRepo(t)
		writeFile(t, root, setupActionRel, `name: Setup
runs:
  using: composite
  steps:
    - uses: dtolnay/rust-toolchain@stable
    - run: echo "${{ hashFiles('vcpkg.json', 'cmake/vcpkg-overlay-triplets-fast/**', 'scripts/qt-toolchain.json', 'scripts/static-qt-features.json', 'snow_shot/packaging/snow-shot-ocr-asset-manifest.json', 'cmake/FetchSnowShotQrModels.cmake', '**/Cargo.lock') }}"
`)
		var stdout, stderr bytes.Buffer
		if code := run([]string{"--root", root}, &stdout, &stderr); code != 1 {
			t.Fatalf("expected exit 1, got %d", code)
		}
		if !strings.Contains(stderr.String(), "[CACHE-06]") {
			t.Fatalf("expected CACHE-06, got: %s", stderr.String())
		}
	})

	t.Run("rejects-workflow-bypassing-shared-action", func(t *testing.T) {
		root := seedValidCacheRepo(t)
		writeFile(t, root, releaseWfRel, "jobs:\n  build:\n    steps:\n      - run: echo custom\n")
		var stdout, stderr bytes.Buffer
		if code := run([]string{"--root", root}, &stdout, &stderr); code != 1 {
			t.Fatalf("expected exit 1, got %d", code)
		}
		if !strings.Contains(stderr.String(), "[CACHE-02]") {
			t.Fatalf("expected CACHE-02, got: %s", stderr.String())
		}
	})
}
