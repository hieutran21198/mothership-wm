//go:build linux && cgo && panel

package main

/*
#include <stdlib.h>
#include "native.h"
#include "generated-map-pointer.h"
#include "map-pointer.h"
#include "screenshot.h"
#include "slash-ui.h"
*/
import "C"

import (
	"errors"
	"fmt"
	"os"
	"strconv"
	"strings"
	"time"
	"unsafe"

	"mothership-wm/internal/domainipc"
)

func panelCommandContext() commandContext {
	ctx := commandContext{
		DefaultNode:        C.panel_default_node_enabled() != 0,
		Screenshot:         C.panel_screenshot_enabled() != 0,
		WindowActions:      C.panel_window_actions_available() != 0,
		NativeSession:      os.Getenv("MOTHERSHIP_NATIVE_SESSION") == "1",
		CoordinatorPreview: os.Getenv(domainipc.CoordinatorPreviewEnv) != "",
	}
	if active != nil {
		active.mu.Lock()
		defer active.mu.Unlock()
		if active.state.Selection.State == "acknowledged" {
			ctx.Node = active.state.Selection.Domain
			ctx.InNode = ctx.Node != "" || active.state.Selection.View == "home_node"
		}
		ctx.Session = active.state.Session
	}
	return ctx
}

// The native adapters submit on the GTK thread. Asynchronous completions may
// originate from the controller; callers marshal UI feedback as needed.
func submitPanelCommand(name string, args []string, done func(error)) {
	ctx := panelCommandContext()
	ctx.Confirmed = true // Native controls perform their own confirmation.
	executeCommand(name, args, ctx, dispatchPanelCommand, done)
}

func dispatchPanelCommand(name string, args []string, ctx commandContext, done func(error)) {
	spec, _ := lookupCommand(name)
	switch spec.Route {
	case domainCommand:
		if active != nil && runDomainCommand(name, args, ctx, done) {
			return
		}
	case shellCommand:
		operation, arg := name, ""
		if len(args) > 0 {
			arg = args[0]
		}
		if spec.Operation != "" {
			operation, arg = strings.SplitN(name, " ", 2)[0], spec.Operation
		}
		cname, carg := C.CString(operation), C.CString(arg)
		message := C.GoString(C.panel_native_command(cname, carg))
		C.free(unsafe.Pointer(cname))
		C.free(unsafe.Pointer(carg))
		if message != "" {
			done(errors.New(message))
		} else {
			done(nil)
		}
		return
	case windowCommand:
		runWindowCommand(spec, args, done)
		return
	}
	done(errors.New("Command is unavailable."))
}

//export panelCommandFromUI
func panelCommandFromUI(name, arg *C.char) {
	var args []string
	if arg != nil {
		args = []string{C.GoString(arg)}
	}
	submitPanelCommand(C.GoString(name), args, func(err error) {
		if err == nil {
			return
		}
		message := C.CString(err.Error())
		C.panel_home_notice(message)
		C.free(unsafe.Pointer(message))
	})
}

// Only the GTK thread reads and replaces this snapshot. A window selection
// from an earlier WM session must never be applied to a reused numeric ID.
var slashCommandContext commandContext

//export panelSlashCommands
func panelSlashCommands() *C.char {
	ctx := panelCommandContext()
	slashCommandContext = ctx
	var b strings.Builder
	fmt.Fprintf(&b, "%s\t%t\n", ctx.Node, ctx.DefaultNode)
	// In a Node, a Home-only command is listed as one that returns Home first.
	home := homeContext(ctx)
	for _, spec := range commandRegistry {
		remote := ""
		switch {
		case spec.Available(ctx):
		case ctx.InNode && spec.Scope == homeScope && spec.Available(home):
			remote = "1"
		default:
			continue
		}
		fmt.Fprintf(&b, "%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\n", spec.Name, spec.Description,
			spec.Arguments, spec.Scope, spec.Usage(), spec.Confirmation, commandKey(spec.Name, ctx.InNode, currentShortcuts()), remote)
	}
	return C.CString(b.String())
}

//export panelSlashRun
func panelSlashRun(name, first, second *C.char, request C.uint64_t, confirmed C.int) {
	command := C.GoString(name)
	var args []string
	for _, arg := range []*C.char{first, second} {
		if arg != nil {
			args = append(args, C.GoString(arg))
		}
	}
	message := func(text string) {
		value := C.CString(text)
		C.slash_ui_command_message(C.guint64(request), value)
		C.free(unsafe.Pointer(value))
	}
	ctx := panelCommandContext()
	if ctx.Session != slashCommandContext.Session {
		message("The session changed. Reopen Slash and try again.")
		return
	}
	if ctx.Node != slashCommandContext.Node || ctx.InNode != slashCommandContext.InNode {
		message("The current view changed. Reopen Slash and try again.")
		return
	}
	ctx.Confirmed = confirmed != 0
	if spec, found := lookupCommand(command); found && ctx.InNode && spec.Scope == homeScope {
		runOnHome(spec, args, ctx, message, func() { C.slash_ui_command_done(C.guint64(request)) })
		return
	}
	executeCommand(command, args, ctx, dispatchPanelCommand, func(err error) {
		switch {
		case err != nil:
			message(err.Error())
		case command == "nodes delete" || command == "nodes force-delete":
			// Keep the destructive operation's outcome visible.
			message(fmt.Sprintf("Deleted %s.", args[0]))
		default:
			C.slash_ui_command_done(C.guint64(request))
		}
	})
}

// homeContext is the view a command would run against after returning Home.
func homeContext(ctx commandContext) commandContext {
	ctx.InNode, ctx.Node = false, ""
	return ctx
}

// runOnHome runs a Home-only command chosen in a Node: it returns Home, waits
// for desktopd to acknowledge that view, then runs the command there. What can
// be refused is refused before the view changes. Once on Home, Slash has
// closed, so a failure is reported as a Home notice.
func runOnHome(spec commandSpec, args []string, ctx commandContext, refuse func(string), left func()) {
	home := homeContext(ctx)
	switch {
	case !spec.Available(home):
		refuse(fmt.Sprintf("Command %q is unavailable on Home.", spec.Name))
		return
	case spec.Confirmation != "" && !ctx.Confirmed:
		refuse("Confirm this command before running it.")
		return
	}
	if err := spec.Validate(args, home); err != nil {
		refuse(err.Error())
		return
	}
	if active == nil {
		refuse("Desktop is busy or unavailable. Try again.")
		return
	}
	active.submitCommand(domainipc.HomeMethod, domainipc.Empty{}, 0, func(err error) {
		if err != nil {
			refuse(err.Error())
			return
		}
		left()
		var attempt func(tries int)
		attempt = func(tries int) {
			onGTK(func() {
				now := panelCommandContext()
				if now.InNode || now.Session != ctx.Session {
					if tries > 0 && now.Session == ctx.Session {
						time.AfterFunc(50*time.Millisecond, func() { attempt(tries - 1) })
					} else {
						panelNotice(fmt.Sprintf("Home did not open in time; %s was not run.", spec.Name))
					}
					return
				}
				now.Confirmed = ctx.Confirmed
				executeCommand(spec.Name, args, now, dispatchPanelCommand, func(err error) {
					if err != nil {
						onGTK(func() { panelNotice(err.Error()) })
					}
				})
			})
		}
		attempt(40)
	})
}

var windowActionSerial uint32
var windowActions = map[uint32]func(error){}

func runWindowCommand(spec commandSpec, args []string, done func(error)) {
	var id uint64
	op := spec.Operation
	if op == "" {
		op = args[0] // Reorder uses a validated direction instead of an ID.
	} else if len(args) != 0 {
		id, _ = strconv.ParseUint(args[0], 10, 64)
	}
	windowActionSerial++
	if windowActionSerial == 0 {
		windowActionSerial++
	}
	serial := windowActionSerial
	action := C.CString(op)
	accepted := C.panel_request_window_action(C.uint32_t(serial), C.uint64_t(id), action)
	C.free(unsafe.Pointer(action))
	if accepted == 0 {
		done(errors.New("Window actions need a newer Mothership compositor."))
		return
	}
	timer := time.AfterFunc(3*time.Second, func() {
		onGTK(func() {
			if finish := windowActions[serial]; finish != nil {
				finish(errors.New("The WM did not acknowledge the window action."))
			}
		})
	})
	windowActions[serial] = func(err error) {
		delete(windowActions, serial)
		timer.Stop()
		done(err)
	}
}

//export panelWindowActionResult
func panelWindowActionResult(serial, status C.uint32_t) {
	finish := windowActions[uint32(serial)]
	if finish == nil {
		return
	}
	switch status {
	case C.MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_STATUS_APPLIED:
		finish(nil)
	case C.MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_STATUS_STALE_TARGET:
		finish(errors.New("Choose a live window in the current Node."))
	case C.MOTHERSHIP_MAP_POINTER_V1_WINDOW_ACTION_STATUS_NO_CHANGE:
		finish(errors.New("No window change was needed or possible."))
	default:
		finish(errors.New("This action is unavailable for the current window or layout."))
	}
}
