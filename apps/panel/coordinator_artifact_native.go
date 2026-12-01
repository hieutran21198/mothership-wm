//go:build linux && cgo && panel

package main

/*
#include "coordinator-preview.h"
*/
import "C"

import (
	"context"
	"encoding/json"
	"fmt"
	"unsafe"

	"mothership-wm/internal/domainipc"
)

type coordinatorFileView struct {
	query            domainipc.PreviewArtifactQuery
	excerpt, message string
	pages            []string
	page             int
	texture          *C.GdkTexture
	widget           *C.GtkWidget
	fullSize         bool
	cancel           context.CancelFunc
}

var coordinatorFile *coordinatorFileView
var fileReaderSlot = make(chan struct{}, 1)

func closeCoordinatorFile() {
	if coordinatorFile == nil {
		return
	}
	f := coordinatorFile
	coordinatorFile = nil
	f.cancel()
	f.releaseWidget()
	if f.texture != nil {
		C.g_object_unref(C.gpointer(unsafe.Pointer(f.texture)))
	}
}

func (f *coordinatorFileView) releaseWidget() {
	if f.widget != nil {
		C.g_object_unref(C.gpointer(unsafe.Pointer(f.widget)))
		f.widget = nil
	}
}

func handleCoordinatorFileAction(op, arg string) bool {
	switch op {
	case "file.open":
		var q domainipc.PreviewArtifactQuery
		if json.Unmarshal([]byte(arg), &q) == nil {
			openCoordinatorFile(q)
		}
	case "file.close":
		if coordinatorFile == nil {
			return true
		}
		value, _ := json.Marshal(coordinatorFile.query)
		closeCoordinatorFile()
		renderCoordinator()
		focusCoordinatorFileAction("file.open", string(value))
	case "file.next", "file.previous", "file.size":
		f := coordinatorFile
		if f == nil {
			return true
		}
		switch op {
		case "file.next":
			if f.page+1 >= len(f.pages) {
				return true
			}
			f.page++
		case "file.previous":
			if f.page == 0 {
				return true
			}
			f.page--
		case "file.size":
			if f.texture == nil {
				return true
			}
			f.fullSize = !f.fullSize
		}
		f.releaseWidget()
		renderCoordinator()
		if op == "file.next" && f.page+1 == len(f.pages) {
			op = "file.previous"
		} else if op == "file.previous" && f.page == 0 {
			op = "file.next"
		}
		focusCoordinatorFileAction(op, "")
	default:
		return false
	}
	return true
}

func openCoordinatorFile(q domainipc.PreviewArtifactQuery) {
	ui := &coordinatorUI
	if !ui.open || !ui.online || q.Objective == 0 || q.Objective != ui.objective || q.Attempt < 1 || q.Node == "" || q.Digest == "" {
		return
	}
	if ui.node != "" && ui.node != q.Node || ui.selectedNode != "" && ui.selectedNode != q.Node {
		return
	}
	var excerpt string
	match := func(files []domainipc.PreviewArtifact) bool {
		for _, a := range files {
			if a.Path == q.Path && a.Digest == q.Digest {
				excerpt = a.Excerpt
				return true
			}
		}
		return false
	}
	scoped := false
	if o := ui.detail.Objective; o != nil && o.ID == q.Objective {
		for _, a := range o.Assignments {
			if a.Target.Node == q.Node && a.Attempt == q.Attempt && match(a.Artifacts) {
				scoped = true
				break
			}
		}
	}
	if !scoped {
		for _, e := range ui.detail.Events {
			if e.Objective == q.Objective && e.Node == q.Node && e.Attempt == q.Attempt && match(e.Artifacts) {
				scoped = true
				break
			}
		}
	}
	if !scoped {
		return
	}
	closeCoordinatorFile()
	ctx, cancel := context.WithCancel(active.ctx)
	f := &coordinatorFileView{query: q, excerpt: excerpt, cancel: cancel}
	coordinatorFile = f
	renderCoordinator()
	focusCoordinatorFileAction("file.close", "")
	go func() {
		select {
		case fileReaderSlot <- struct{}{}:
		case <-ctx.Done():
			return
		}
		defer func() { <-fileReaderSlot }()
		if ctx.Err() != nil {
			return
		}
		loc, err := coordinatorCall[domainipc.PreviewArtifactLocation](domainipc.CoordinatorArtifactGet, q)
		if ctx.Err() != nil {
			return
		}
		var file returnedFile
		if err == nil {
			file, err = readReturnedFile(q, loc)
		}
		if ctx.Err() != nil {
			return
		}
		onGTK(func() {
			if coordinatorFile != f {
				return
			}
			if err != nil {
				f.message = err.Error()
			} else if img := file.image; img != nil {
				f.texture = C.coordinator_file_texture((*C.guchar)(unsafe.Pointer(&img.Pix[0])), C.int(img.Bounds().Dx()), C.int(img.Bounds().Dy()), C.int(img.Stride))
			} else {
				f.pages = file.pages
			}
			renderCoordinator()
		})
	}()
}

func focusCoordinatorFileAction(op, value string) {
	withCoordinatorText([]string{op, value}, func(v []*C.char) { C.coordinator_preview_focus_action(v[0], v[1]) })
}

func renderOpenCoordinatorFile() bool {
	f := coordinatorFile
	if f == nil {
		return false
	}
	coordinatorButton("Back to result", "file.close", "")
	coordinatorLine(f.query.Path, "notification-title")
	coordinatorLine(fmt.Sprintf("%s · attempt %d", f.query.Node, f.query.Attempt), "coordinator-meta")
	switch {
	case f.message != "":
		coordinatorLine(f.message, "notification-body")
		if f.excerpt != "" {
			coordinatorLine("Recorded excerpt", "coordinator-meta")
			withCoordinatorText([]string{f.excerpt}, func(v []*C.char) { C.coordinator_preview_excerpt(v[0]) })
		}
	case f.texture != nil:
		coordinatorLine(fmt.Sprintf("%d × %d", int(C.gdk_texture_get_width(f.texture)), int(C.gdk_texture_get_height(f.texture))), "coordinator-meta")
		label := "Full size"
		if f.fullSize {
			label = "Fit to view"
		}
		coordinatorButton(label, "file.size", "")
		if f.widget == nil {
			f.widget = C.coordinator_file_image_new(f.texture, cBool(f.fullSize))
		}
	case len(f.pages) > 0:
		if len(f.pages) > 1 {
			coordinatorLine(fmt.Sprintf("Page %d of %d", f.page+1, len(f.pages)), "coordinator-meta")
			if f.page > 0 {
				coordinatorButton("Previous page", "file.previous", "")
			}
			if f.page+1 < len(f.pages) {
				coordinatorButton("Next page", "file.next", "")
			}
		}
		if f.pages[f.page] == "" {
			coordinatorLine("Empty file", "coordinator-meta")
		} else if f.widget == nil {
			withCoordinatorText([]string{f.pages[f.page]}, func(v []*C.char) { f.widget = C.coordinator_file_text_new(v[0]) })
		}
	default:
		coordinatorLine("Opening recorded version…", "coordinator-meta")
	}
	if f.widget != nil {
		C.coordinator_file_mount(f.widget)
	}
	return true
}
