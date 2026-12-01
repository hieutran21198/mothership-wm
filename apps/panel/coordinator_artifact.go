package main

import (
	"bytes"
	"crypto/sha256"
	"errors"
	"fmt"
	"image"
	"image/draw"
	"image/jpeg"
	"image/png"
	"io"
	"os"
	"path/filepath"
	"unicode/utf8"

	"mothership-wm/internal/domainipc"
	"mothership-wm/internal/workspacefile"
)

type returnedFile struct {
	pages []string
	image *image.NRGBA
}

func readReturnedFile(q domainipc.PreviewArtifactQuery, loc domainipc.PreviewArtifactLocation) (returnedFile, error) {
	var empty returnedFile
	if !filepath.IsAbs(loc.Workspace) || !filepath.IsLocal(q.Path) || loc.Path != q.Path || len(q.Digest) != sha256.Size*2 || loc.Digest != q.Digest {
		return empty, errors.New("The recorded file location is unavailable.")
	}
	root, err := os.OpenRoot(loc.Workspace)
	if err != nil {
		return empty, errors.New("The ship workspace is unavailable.")
	}
	defer root.Close()
	data, err := workspacefile.Read(root, q.Path)
	if err != nil {
		return empty, err
	}
	if fmt.Sprintf("%x", sha256.Sum256(data)) != q.Digest {
		return empty, errors.New("The file has changed since this attempt returned it.")
	}
	if bytes.HasPrefix(data, []byte("\x89PNG\r\n\x1a\n")) {
		return readReturnedImage(data, png.DecodeConfig, png.Decode)
	}
	if bytes.HasPrefix(data, []byte{0xff, 0xd8}) {
		return readReturnedImage(data, jpeg.DecodeConfig, jpeg.Decode)
	}
	if !workspacefile.IsText(data) {
		return empty, errors.New("This binary file matches its recorded digest. Inline viewing supports text, PNG and JPEG.")
	}
	if len(data) == 0 {
		return returnedFile{pages: []string{""}}, nil
	}
	var result returnedFile
	for len(data) > 0 {
		const pageSize = 4096
		n := min(pageSize, len(data))
		if n < len(data) {
			if last := bytes.LastIndexByte(data[:n], '\n'); last >= n/2 {
				n = last + 1
			} else {
				for !utf8.RuneStart(data[n]) {
					n--
				}
			}
		}
		result.pages = append(result.pages, string(data[:n]))
		data = data[n:]
	}
	return result, nil
}

func readReturnedImage(data []byte, config func(io.Reader) (image.Config, error), decode func(io.Reader) (image.Image, error)) (returnedFile, error) {
	var empty returnedFile
	size, err := config(bytes.NewReader(data))
	if err != nil {
		return empty, errors.New("The recorded image could not be decoded.")
	}
	if size.Width < 1 || size.Height < 1 || size.Width > 8192 || size.Height > 8192 || size.Width*size.Height > 16<<20 {
		return empty, errors.New("The recorded image exceeds the inline limit of 8192 pixels per side or 16 megapixels.")
	}
	src, err := decode(bytes.NewReader(data))
	if err != nil {
		return empty, errors.New("The recorded image could not be decoded.")
	}
	if rgba, ok := src.(*image.NRGBA); ok {
		return returnedFile{image: rgba}, nil
	}
	rgba := image.NewNRGBA(src.Bounds())
	draw.Draw(rgba, rgba.Bounds(), src, src.Bounds().Min, draw.Src)
	return returnedFile{image: rgba}, nil
}
