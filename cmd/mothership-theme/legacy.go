package main

import (
	"crypto/sha256"
	"fmt"
	"io"
	"io/fs"
	"os"
	"path/filepath"
)

// Fingerprints of the complete trees produced by the former GTK-only installer.
// A hand-edited install is the user's theme and must keep its name and contents.
func legacyClassic(dir, suffix string) bool {
	expected := "05b2cad28ec0f97affebfdcc3fb42f1a50d15261849d7bca630cb8517473ddc1"
	if suffix != "" {
		expected = "17bc12519f021ae440f3cc9afcd5c0e44304efb66b3c47e2e237bdbff2c5d5d5"
	}
	h := sha256.New()
	err := fs.WalkDir(os.DirFS(dir), ".", func(path string, ent fs.DirEntry, err error) error {
		if err != nil {
			return err
		}
		if ent.IsDir() {
			if path != "." && path != "gtk-4.0" && path != "gtk-4.0/assets" {
				return fs.ErrInvalid
			}
			return nil
		}
		info, err := ent.Info()
		if err != nil {
			return err
		}
		if !info.Mode().IsRegular() || info.Size() > 1<<20 {
			return fs.ErrInvalid
		}
		f, err := os.Open(filepath.Join(dir, path))
		if err != nil {
			return err
		}
		defer f.Close()
		fmt.Fprintf(h, "%d:%s:%d:", len(path), path, info.Size())
		_, err = io.Copy(h, f)
		return err
	})
	return err == nil && fmt.Sprintf("%x", h.Sum(nil)) == expected
}
