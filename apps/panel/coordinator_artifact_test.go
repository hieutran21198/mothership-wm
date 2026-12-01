package main

import (
	"bytes"
	"crypto/sha256"
	"fmt"
	"image"
	"image/color"
	"image/jpeg"
	"image/png"
	"io"
	"os"
	"path/filepath"
	"strings"
	"testing"
	"unicode/utf8"

	"mothership-wm/internal/domainipc"
)

func artifactFixture(t *testing.T, data []byte) (domainipc.PreviewArtifactQuery, domainipc.PreviewArtifactLocation) {
	t.Helper()
	dir := t.TempDir()
	q := domainipc.PreviewArtifactQuery{Objective: 5, Node: "Docs", Attempt: 2, Path: "output", Digest: fmt.Sprintf("%x", sha256.Sum256(data))}
	if err := os.WriteFile(filepath.Join(dir, q.Path), data, 0600); err != nil {
		t.Fatal(err)
	}
	return q, domainipc.PreviewArtifactLocation{Workspace: dir, Path: q.Path, Digest: q.Digest}
}

func TestReturnedFileTextPagesPreserveEveryRune(t *testing.T) {
	want := strings.Repeat("Nội dung của tài liệu.", 289) + "\n" + strings.Repeat("bản mới\t", 791)
	q, location := artifactFixture(t, []byte(want))
	got, err := readReturnedFile(q, location)
	if err != nil || len(got.pages) < 2 || strings.Join(got.pages, "") != want {
		t.Fatalf("incomplete file, %d pages: %v", len(got.pages), err)
	}
	for _, p := range got.pages {
		if !utf8.ValidString(p) || len(p) > 4096 {
			t.Fatal("invalid UTF-8 page boundary")
		}
	}
}

func TestReturnedFileRefusesAChangedVersion(t *testing.T) {
	q, l := artifactFixture(t, []byte("recorded"))
	full := filepath.Join(l.Workspace, l.Path)
	if err := os.WriteFile(full, []byte("replaced"), 0600); err != nil {
		t.Fatal(err)
	}
	if got, err := readReturnedFile(q, l); err == nil || len(got.pages) != 0 {
		t.Fatal("displayed substituted bytes")
	}
	if err := os.Remove(full); err != nil {
		t.Fatal(err)
	}
	if _, err := readReturnedFile(q, l); err == nil {
		t.Fatal("missing file reported as available")
	}
}

func TestReturnedImageUsesRecordedBytes(t *testing.T) {
	img := image.NewNRGBA(image.Rect(0, 0, 40, 25))
	img.Set(12, 4, color.NRGBA{R: 50, G: 120, B: 120, A: 255})
	for _, format := range []string{"png", "jpeg"} {
		t.Run(format, func(t *testing.T) {
			var buf bytes.Buffer
			var err error
			if format == "png" {
				err = png.Encode(&buf, img)
			} else {
				err = jpeg.Encode(&buf, img, nil)
			}
			if err != nil {
				t.Fatal(err)
			}
			q, l := artifactFixture(t, buf.Bytes())
			got, err := readReturnedFile(q, l)
			if err != nil || got.image == nil || got.image.Bounds() != img.Bounds() {
				t.Fatalf("cannot display %s: %v", format, err)
			}
		})
	}
	_, err := readReturnedImage(nil, func(io.Reader) (image.Config, error) { return image.Config{Width: 6000, Height: 6000}, nil }, func(io.Reader) (image.Image, error) { t.Fatal("decoded an oversized image"); return nil, nil })
	if err == nil {
		t.Fatal("oversized image was accepted")
	}
}
