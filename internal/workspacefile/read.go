// Package workspacefile reads the returned evidence in a managed ship's workspace.
package workspacefile

import (
	"bytes"
	"errors"
	"io"
	"os"
	"path/filepath"
	"syscall"
	"unicode"
	"unicode/utf8"
)

const MaxSize = 4 << 20

// Read opens a regular file under root. Check size again on the opened
// descriptor and bound the read in case a producer grows or replaces it.
func Read(root *os.Root, path string) ([]byte, error) {
	unavailable := errors.New("Unavailable in the ship workspace")
	if !filepath.IsLocal(path) {
		return nil, unavailable
	}
	info, err := root.Stat(path)
	if err != nil || !info.Mode().IsRegular() {
		return nil, unavailable
	}
	file, err := root.OpenFile(path, os.O_RDONLY|syscall.O_NONBLOCK, 0)
	if err != nil {
		return nil, unavailable
	}
	defer file.Close()
	info, err = file.Stat()
	if err != nil || !info.Mode().IsRegular() {
		return nil, unavailable
	}
	tooLarge := errors.New("File exceeds the 4 MiB review limit")
	if info.Size() > MaxSize {
		return nil, tooLarge
	}
	data, err := io.ReadAll(io.LimitReader(file, MaxSize+1))
	if err != nil {
		return nil, unavailable
	}
	if len(data) > MaxSize {
		return nil, tooLarge
	}
	return data, nil
}

func IsText(data []byte) bool {
	return utf8.Valid(data) && bytes.IndexFunc(data, func(r rune) bool {
		return unicode.IsControl(r) && r != '\n' && r != '\r' && r != '\t'
	}) < 0
}
