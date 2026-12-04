//go:build linux && cgo && panel

package main

/*
#include <stdlib.h>
#include "app-grid.h"
#include "native.h"
*/
import "C"

import (
	"context"
	"errors"
	"fmt"
	"os"
	"slices"
	"strconv"
	"sync/atomic"
	"time"
	"unsafe"

	"mothership-wm/internal/domainipc"
)

// runDomainCommand translates validated requests into existing desktop,
// application launch, and preference operations. Call it on the GTK thread.
func runDomainCommand(name string, args []string, ctx commandContext, done func(error)) bool {
	if done == nil {
		done = func(error) {}
	}
	if runAgentCommand(name, args, ctx, done) {
		return true
	}
	switch name {
	case "home":
		active.submitCommand(domainipc.HomeMethod, domainipc.Empty{}, 0, done)
	case "back":
		active.mu.Lock()
		previous, known := active.trail.back(active.state.Domains)
		active.mu.Unlock()
		switch {
		case !known:
			done(errors.New("There is no previous view to return to."))
		case previous.home:
			active.submitCommand(domainipc.HomeMethod, domainipc.Empty{}, 0, done)
		default:
			active.connect(previous.node, 0, done)
		}
	case "nodes new":
		createPanelNode(args[0], done)
	case "nodes connect":
		connectPanelNode(args[0], ctx, done)
	case "nodes rename":
		renamePanelNode(args[0], args[1], ctx.Session, done)
	case "nodes delete", "nodes force-delete":
		deletePanelNode(args[0], name == "nodes force-delete", done)
	case "nodes sleep":
		sleepPanelNode(args[0], done)
	case "nodes wake":
		wakePanelNode(args[0], done)
	case "nodes launch":
		node := ctx.Node
		if len(args) > 0 {
			node = args[0]
		}
		if node == "" {
			done(errors.New("Choose a named Node."))
		} else if message := startLoadout(node); message != "" {
			done(errors.New(message))
		} else {
			done(nil)
		}
	case "nodes save-loadout", "nodes clear-loadout", "nodes launch-on-entry":
		runLoadoutCommand(name, args, ctx, done)
	case "windows":
		focusPanelWindow(commandWindowRef(ctx, args[0]), done)
	case "windows move", "windows home":
		var node string
		if name == "windows move" {
			node, args = args[0], args[1:]
		}
		movePanelWindow(commandWindowRef(ctx, args[0]), node, false, done)
	case "layout":
		mode := args[0]
		restore := mode == "restore-flow"
		if restore {
			mode = domainipc.Flow
		}
		layoutPanelNode(ctx.Node, mode, restore, done)
	case "windows next":
		active.submitCommand(domainipc.NextMethod, domainipc.DomainBody{Domain: ctx.Node}, 0, done)
	case "nodes silent":
		done(runSilentCommand(args, ctx))
	case "notices mark-read":
		markNotificationsRead(commandNotificationScope(ctx))
		done(nil)
	case "notices clear":
		done(clearNotifications(commandNotificationScope(ctx)))
	case "missions clear":
		clearMissionHistory(done)
	case "lock":
		lockPanelHost(done)
	case "apps":
		done(launchCatalogApp(args[0], ctx))
	case "terminal", "files":
		key, executable := "com.mitchellh.ghostty.desktop", "ghostty"
		if name == "files" {
			key, executable = "com.system76.CosmicFiles.desktop", "cosmic-files"
		}
		done(launchPanelApp(nil, key, executable, false, ctx.Node, ctx.Session))
	default:
		return false
	}
	return true
}

func createPanelNode(node string, done func(error)) {
	active.submitCommand(domainipc.CreateMethod, domainipc.CreateBody{Domain: node}, 0, done)
}

// connectPanelNode takes a Node name or a shortcut number. A name wins, so a
// Node called "2" stays reachable whatever number it holds.
func connectPanelNode(target string, ctx commandContext, done func(error)) {
	numbered := len(target) == 1 && target[0] >= '1' && target[0] <= '9'
	if numbered && !slices.Contains(notificationSnapshot().Domains, target) {
		openNumberedNode(target, ctx, done)
		return
	}
	active.connect(target, 0, done)
}

func openNumberedNode(raw string, ctx commandContext, done func(error)) {
	slot, _ := strconv.Atoi(raw)
	if slot == 1 {
		// Number 1 is Home, or the Default Node where that is enabled.
		if ctx.DefaultNode {
			active.connect("", 0, done)
		} else {
			active.submitCommand(domainipc.HomeMethod, domainipc.Empty{}, 0, done)
		}
		return
	}
	for _, p := range notificationSnapshot().NodeProfiles {
		if p.Shortcut == slot && p.Domain != "" {
			active.connect(p.Domain, 0, done)
			return
		}
	}
	done(fmt.Errorf("No Node assigned to %d.", slot))
}

func renamePanelNode(from, to, session string, done func(error)) {
	_, launching := loadoutRunning.Load(from)
	if launching || active.launches.hasDestination(session, from) {
		done(errors.New("Apps are still launching into this Node. Try again in a moment."))
		return
	}
	active.submitCommand(domainipc.RenameMethod, domainipc.RenameBody{Domain: from, Name: to}, 0, done)
}

func deletePanelNode(node string, force bool, done func(error)) {
	active.submitCommand(domainipc.DeleteMethod, domainipc.DeleteBody{Domain: node, Force: force}, 0, func(err error) {
		if err == nil {
			panelNotice("Deleted " + node + ".")
		}
		done(err)
	})
}

func runLoadoutCommand(name string, args []string, ctx commandContext, done func(error)) {
	node := ctx.Node
	if name == "nodes launch-on-entry" && len(args) > 1 {
		node = args[1]
	} else if name != "nodes launch-on-entry" && len(args) > 0 {
		node = args[0]
	}
	if !slices.Contains(notificationSnapshot().Domains, node) {
		done(errors.New("Choose an existing named Node."))
		return
	}
	switch name {
	case "nodes save-loadout":
		saveLoadout(node, func(message string, err error) {
			if err == nil {
				loadoutResult(node, true, message)
			}
			done(err)
		})
	case "nodes clear-loadout":
		clearLoadout(node, done)
	case "nodes launch-on-entry":
		done(saveLaunchOnEntry(node, args[0] == "on"))
	}
}

func commandWindowRef(ctx commandContext, raw string) domainipc.WindowRef {
	id, _ := strconv.ParseUint(raw, 10, 64)
	return domainipc.WindowRef{Session: ctx.Session, WindowID: id}
}

func focusPanelWindow(ref domainipc.WindowRef, done func(error)) {
	active.submitCommand(domainipc.FocusWindowMethod, ref, 0, func(err error) {
		done(windowCommandError(err))
	})
}

func movePanelWindow(ref domainipc.WindowRef, node string, fromHome bool, done func(error)) {
	method, body := domainipc.UnassignMethod, any(ref)
	if node != "" {
		method = domainipc.AssignMethod
		body = domainipc.AssignBody{Session: ref.Session, WindowID: ref.WindowID, Domain: node, FromHome: fromHome}
	}
	active.submitCommand(method, body, 0, func(err error) {
		if done != nil {
			done(windowCommandError(err))
		}
	})
}

func layoutPanelNode(node, mode string, restoreFlow bool, done func(error)) {
	active.submitCommand(domainipc.LayoutMethod, domainipc.LayoutBody{Domain: node, Mode: mode, RestoreFlow: restoreFlow}, 0, done)
}

func runSilentCommand(args []string, ctx commandContext) error {
	node := ctx.Node
	if len(args) > 1 {
		if node = args[1]; !slices.Contains(notificationSnapshot().Domains, node) {
			return errors.New("Choose an existing named Node.")
		}
	} else if node == "" && ctx.InNode {
		node = noticeDefault
	}
	if node == "" {
		return errors.New("Name a Node, or run this inside one.")
	}
	if len(args) == 0 || args[0] == "toggle" {
		return toggleSilentMode(node)
	}
	switch args[0] {
	case "off":
		return saveSilentMode(node, silentOff)
	case "notices":
		return saveSilentMode(node, silentNotices)
	case "audio":
		if !silentAudioAvailable() {
			return errors.New("Audio control needs pactl.")
		}
		return saveSilentMode(node, silentAudio)
	default:
		return errors.New("Use off, notices, audio, or toggle.")
	}
}

func commandNotificationScope(ctx commandContext) string {
	if ctx.InNode && ctx.Node == "" {
		return noticeDefault
	}
	return ctx.Node
}

func launchCatalogApp(id string, ctx commandContext) error {
	entry := C.CString(id)
	defer C.free(unsafe.Pointer(entry))
	var executable *C.char
	var dbus C.int
	info := C.app_catalog_find(entry, &executable, &dbus)
	if info == nil {
		return errors.New("That app is no longer installed.")
	}
	defer C.g_object_unref(C.gpointer(info))
	if C.g_app_info_should_show((*C.GAppInfo)(unsafe.Pointer(info))) == 0 {
		return errors.New("That app is unavailable in the installed app catalog.")
	}
	return launchPanelApp(info, id, C.GoString(executable), dbus != 0, ctx.Node, ctx.Session)
}

func launchPanelApp(info *C.GDesktopAppInfo, id, executable string, dbus bool, node, session string) error {
	if message := launchGridEntry(info, id, executable, dbus, node, session, nil); message != "" {
		return errors.New(message)
	}
	return nil
}

func panelNotice(message string) {
	text := C.CString(message)
	C.panel_home_notice(text)
	C.free(unsafe.Pointer(text))
}

var hostLockBusy atomic.Bool

func lockPanelHost(done func(error)) {
	if !hostLockBusy.CompareAndSwap(false, true) {
		done(errors.New("A host lock request is already in progress."))
		return
	}
	go func() {
		defer hostLockBusy.Store(false)
		ctx, cancel := context.WithTimeout(active.ctx, 2500*time.Millisecond)
		defer cancel()
		message, err := lockHost(ctx, os.Getenv("XDG_SESSION_ID"), os.Getuid(), runHomeCommand)
		if err == nil {
			panelNotice(message)
		}
		done(err)
	}()
}
