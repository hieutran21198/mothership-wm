//go:build linux && cgo && panel

package main

/*
#include "media-bus.h"
#include "media-player.h"
*/
import "C"

import (
	"context"
	"fmt"
	"io"
	"net/http"
	"net/url"
	"os"
	"path/filepath"
	"sync/atomic"
	"syscall"
	"time"
	"unsafe"
)

// The GTK thread owns replacement of the active player subscriptions.
var cancelMediaMonitor, cancelMediaArtwork context.CancelFunc

//export panelMediaProcessInNode
func panelMediaProcessInNode(pid C.int, scope *C.char) C.int {
	if active == nil || pid <= 1 {
		return 0
	}
	s := audioSelection(active)
	node := audioNodeSelected(s)
	if !s.WMReady || node == "" || node != C.GoString(scope) {
		return 0
	}
	_, owner := audioOwnerForProcess(audioOwners(s.Windows), int(pid), procAudioParent)
	return cBool(owner == node)
}

//export panelMediaMonitor
func panelMediaMonitor(pid C.int, generation C.uint) {
	if cancelMediaMonitor != nil {
		cancelMediaMonitor()
		cancelMediaMonitor = nil
	}
	if pid <= 0 || active == nil {
		return
	}
	ctx, cancel := context.WithCancel(active.ctx)
	cancelMediaMonitor = cancel
	go runMediaMonitor(ctx, int(pid), generation)
}

func runMediaMonitor(ctx context.Context, pid int, generation C.uint) {
	changed := make(chan struct{}, 1)
	go subscribeAudio(ctx, func() {
		select {
		case changed <- struct{}{}:
		default:
		}
	})

	var capture context.CancelFunc
	var captureDone <-chan struct{}
	var observed audioKey
	type reading struct {
		stream uint64
		levels [mediaLevels]float64
	}
	var streamVersion atomic.Uint64
	var latest atomic.Pointer[reading]
	var queued atomic.Bool
	defer func() {
		if capture != nil {
			capture()
		}
	}()
	post := func(version uint64, frame [mediaLevels]float64) {
		if version != streamVersion.Load() {
			return
		}
		// GTK reads only the newest frame, so keep the strongest kick that
		// arrived since its last read.
		next := &reading{stream: version, levels: frame}
		for {
			old := latest.Load()
			if old != nil && old.stream == version {
				next.levels[mediaKick] = max(frame[mediaKick], old.levels[mediaKick])
			}
			if latest.CompareAndSwap(old, next) {
				break
			}
		}
		if !queued.CompareAndSwap(false, true) {
			return
		}
		onGTK(func() {
			queued.Store(false)
			if data := latest.Swap(nil); data != nil && data.stream == streamVersion.Load() && ctx.Err() == nil {
				C.media_player_levels(generation, (*C.double)(unsafe.Pointer(&data.levels[0])))
			}
		})
	}
	resample := func() {
		streams, err := captureAudio(ctx)
		key, found := mediaStream(streams, pid, procAudioParent)
		if found && capture != nil && key == observed {
			return
		}
		if capture != nil {
			streamVersion.Add(1)
			capture()
			capture, captureDone = nil, nil
			onGTK(func() { C.media_player_levels(generation, nil) })
		}
		if err != nil || !found || ctx.Err() != nil {
			return
		}
		child, cancel := context.WithCancel(ctx)
		version := streamVersion.Add(1)
		capture, observed = cancel, key
		done := make(chan struct{})
		captureDone = done
		go func() {
			defer close(done)
			a := newMediaAnalyzer()
			readAudioMonitor(child, key.Index, bassHop, func(samples []float32) {
				if child.Err() == nil {
					post(version, a.frame(samples))
				}
			})
		}()
	}

	resample()
	// Retry when the audio server or a stream monitor was temporarily absent.
	retry := time.NewTicker(2 * time.Second)
	defer retry.Stop()
	for {
		select {
		case <-ctx.Done():
			return
		case <-changed:
			resample()
		case <-captureDone:
			streamVersion.Add(1)
			capture()
			capture, captureDone = nil, nil
			onGTK(func() { C.media_player_levels(generation, nil) })
		case <-retry.C:
			if capture == nil {
				resample()
			}
		}
	}
}

const maxMediaArt = 5 << 20

//export panelMediaArtwork
func panelMediaArtwork(uri *C.char, generation C.uint) {
	if cancelMediaArtwork != nil {
		cancelMediaArtwork()
		cancelMediaArtwork = nil
	}
	if uri == nil || active == nil {
		return
	}
	value := C.GoString(uri)
	ctx, cancel := context.WithTimeout(active.ctx, 3*time.Second)
	cancelMediaArtwork = cancel
	go func() {
		defer cancel()
		data, err := readMediaArtwork(ctx, value)
		if err != nil || len(data) == 0 || ctx.Err() != nil {
			return
		}
		onGTK(func() {
			C.media_player_art(generation, (*C.guint8)(unsafe.Pointer(&data[0])), C.gsize(len(data)))
		})
	}()
}

func readMediaArtwork(ctx context.Context, value string) ([]byte, error) {
	u, err := url.Parse(value)
	if err != nil {
		return nil, err
	}
	var reader io.ReadCloser
	switch u.Scheme {
	case "file":
		if (u.Host != "" && u.Host != "localhost") || !filepath.IsAbs(u.Path) {
			return nil, fmt.Errorf("invalid artwork path")
		}
		f, err := os.OpenFile(u.Path, os.O_RDONLY|syscall.O_NONBLOCK, 0)
		if err != nil {
			return nil, err
		}
		info, err := f.Stat()
		if err != nil || !info.Mode().IsRegular() || info.Size() > maxMediaArt {
			f.Close()
			return nil, fmt.Errorf("artwork is not a small regular file")
		}
		reader = f
	case "http", "https":
		if u.User != nil {
			return nil, fmt.Errorf("artwork URL contains credentials")
		}
		request, err := http.NewRequestWithContext(ctx, http.MethodGet, u.String(), nil)
		if err != nil {
			return nil, err
		}
		response, err := http.DefaultClient.Do(request)
		if err != nil {
			return nil, err
		}
		if response.StatusCode != http.StatusOK || response.ContentLength > maxMediaArt {
			response.Body.Close()
			return nil, fmt.Errorf("artwork request did not return a small image")
		}
		reader = response.Body
	default:
		return nil, fmt.Errorf("unsupported artwork URL")
	}
	defer reader.Close()
	data, err := io.ReadAll(io.LimitReader(reader, maxMediaArt+1))
	if len(data) > maxMediaArt {
		return nil, fmt.Errorf("artwork exceeds size limit")
	}
	return data, err
}
