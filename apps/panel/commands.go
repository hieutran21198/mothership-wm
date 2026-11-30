package main

import (
	"errors"
	"fmt"
	"regexp"
	"slices"
	"strconv"
	"strings"

	"mothership-wm/internal/domainipc"
)

type commandScope string

const (
	globalCommand  commandScope = "Global"
	homeScope      commandScope = "Home"
	nodeCommand    commandScope = "Node"
	contextCommand commandScope = "Current view"
)

type commandRoute uint8

const (
	domainCommand commandRoute = iota
	shellCommand
	windowCommand
	catalogCommand
)

type commandRequirement uint8

const (
	noRequirement commandRequirement = iota
	screenshotRequired
	nestedHostRequired
	namedNodeIfInside
)

type commandContext struct {
	inNode, confirmed                                     bool
	node, session                                         string
	screenshot, defaultNode, nativeSession, windowActions bool
}

type commandSpec struct {
	name, description, arguments string
	scope                        commandScope
	requires                     commandRequirement
	route                        commandRoute
	// Operation is the command accepted by the WM, independent of the
	// command's public name. Confirmation is displayed by the caller.
	operation, confirmation string
}

var commandRegistry = []commandSpec{
	{name: "apps", description: "Launch an installed app in the current view", arguments: "app", scope: globalCommand},
	{name: "nodes", description: "Connect using a Node shortcut number", arguments: "node-or-slot", scope: globalCommand},
	{name: "windows", description: "Find and focus a window across Nodes", arguments: "window", scope: globalCommand},
	{name: "missions", description: "Open the Mission Log", scope: homeScope, route: shellCommand},
	{name: "missions clear", description: "Clear all recorded Mission Log days", scope: homeScope, confirmation: "Clear all Mission Log history? Press Enter to confirm or Esc to cancel."},
	{name: "systems", description: "Open the Systems board", scope: homeScope, route: shellCommand},
	{name: "notifications", description: "Open notifications for the current view", scope: contextCommand, route: shellCommand},
	{name: "notifications mark-read", description: "Mark notifications read in the current scope", scope: contextCommand},
	{name: "notifications clear", description: "Clear notification history in the current scope", scope: contextCommand, confirmation: "Clear notification history? On Home this clears all sources. Press Enter to confirm or Esc to cancel."},
	{name: "settings", description: "Open settings for the current view", scope: contextCommand, route: shellCommand},
	{name: "screenshot", description: "Open the screenshot chooser", scope: globalCommand, requires: screenshotRequired, route: shellCommand},
	{name: "calendar", description: "Open the calendar", scope: homeScope, route: shellCommand},
	{name: "telemetry", description: "Open the CPU and memory readouts", scope: homeScope, route: shellCommand},
	{name: "home", description: "Return to Home", scope: globalCommand},
	{name: "node launch", description: "Launch missing apps from the current Node’s loadout", scope: nodeCommand, requires: namedNodeIfInside},
	{name: "node next", description: "Focus the next window in the current Node", scope: nodeCommand},
	{name: "node layout", description: "Change the current Node layout", arguments: "stack|float|flow|flow-horizontal|flow-vertical|stage|restore-flow", scope: nodeCommand},
	{name: "node volume", description: "Open the current Node's volume controls", scope: nodeCommand, route: shellCommand},
	{name: "node silent", description: "Control Silent Running for the current Node", arguments: "off|notices|audio|toggle?", scope: nodeCommand},
	{name: "nodes connect", description: "Connect to a named Node", arguments: "node", scope: homeScope},
	{name: "nodes number", description: "Connect using a Node shortcut number", arguments: "slot", scope: globalCommand},
	{name: "nodes new", description: "Create an empty Node", arguments: "name", scope: homeScope},
	{name: "nodes rename", description: "Rename a Node and retain its windows and loadout", arguments: "node,name", scope: homeScope},
	{name: "nodes delete", description: "Delete an empty Node", arguments: "node", scope: homeScope, confirmation: "Delete %s? Press Enter to confirm or Esc to cancel."},
	{name: "nodes force-delete", description: "Delete a Node and keep its windows open on Home", arguments: "node", scope: homeScope, confirmation: "Force delete %s? Its windows return to the Home map and stay open. Press Enter to confirm or Esc to cancel."},
	{name: "nodes launch", description: "Launch missing apps from a Node's loadout", arguments: "node", scope: homeScope},
	{name: "nodes save-loadout", description: "Save the current apps as a Node loadout", arguments: "node?", scope: globalCommand, requires: namedNodeIfInside},
	{name: "nodes clear-loadout", description: "Clear a Node's saved loadout", arguments: "node?", scope: globalCommand, requires: namedNodeIfInside},
	{name: "nodes launch-on-entry", description: "Set whether a Node launches its loadout on entry", arguments: "on|off,node?", scope: globalCommand, requires: namedNodeIfInside},
	{name: "windows move", description: "Move a window to a Node and keep the current view", arguments: "node,window", scope: globalCommand},
	{name: "windows home", description: "Return a window to the Home Inbox", arguments: "window", scope: globalCommand},
	{name: "windows previews", description: "Open the Node's window preview tray", scope: nodeCommand, route: shellCommand},
	{name: "windows close", description: "Ask the focused or chosen window to close", arguments: "window?", scope: nodeCommand, route: windowCommand, operation: "close"},
	{name: "windows minimize", description: "Minimize the focused or chosen window", arguments: "window?", scope: nodeCommand, route: windowCommand, operation: "minimize"},
	{name: "windows minimize-group", description: "Minimize the focused or chosen window's group", arguments: "window?", scope: nodeCommand, route: windowCommand, operation: "minimize-group"},
	{name: "windows restore", description: "Restore and focus the chosen window", arguments: "window", scope: nodeCommand, route: windowCommand, operation: "restore"},
	{name: "windows maximize", description: "Toggle maximization for the focused or chosen window", arguments: "window?", scope: nodeCommand, route: windowCommand, operation: "maximize"},
	{name: "windows float", description: "Toggle floating for the focused or chosen window", arguments: "window?", scope: nodeCommand, route: windowCommand, operation: "float"},
	{name: "windows pin", description: "Pin the focused or chosen window", arguments: "window?", scope: nodeCommand, route: windowCommand, operation: "pin"},
	{name: "windows unpin", description: "Unpin the focused or chosen window", arguments: "window?", scope: nodeCommand, route: windowCommand, operation: "unpin"},
	{name: "windows reorder", description: "Reorder the focused window within Flow", arguments: "left|right|up|down", scope: nodeCommand, route: windowCommand},
	{name: "settings display", description: "Open display settings", scope: homeScope, route: shellCommand},
	{name: "settings shortcuts", description: "Open the shortcut editor", scope: homeScope, route: shellCommand},
	{name: "settings fleet", description: "Open Fleet Settings", scope: homeScope, route: shellCommand},
	{name: "settings dock", description: "Open Home dock settings", scope: homeScope, route: shellCommand},
	{name: "settings reload", description: "Reload the saved Panel configuration", scope: homeScope, route: shellCommand},
	{name: "systems sound", description: "Open the Sound board", scope: homeScope, route: shellCommand},
	{name: "systems bluetooth", description: "Open Bluetooth controls", scope: homeScope, route: shellCommand},
	{name: "systems scan", description: "Scan for Bluetooth devices", scope: homeScope, route: shellCommand},
	{name: "systems network", description: "Open network controls", scope: homeScope, route: shellCommand},
	{name: "systems wifi scan", description: "Scan for Wi-Fi networks", scope: homeScope, route: shellCommand},
	{name: "systems mute", description: "Toggle output mute", scope: homeScope, route: shellCommand},
	{name: "systems mic-mute", description: "Toggle microphone mute", scope: homeScope, route: shellCommand},
	{name: "systems volume", description: "Set default output volume", arguments: "percent", scope: homeScope, route: shellCommand},
	{name: "systems mic-volume", description: "Set default microphone volume", arguments: "percent", scope: homeScope, route: shellCommand},
	{name: "systems bluetooth power", description: "Set Bluetooth power", arguments: "on|off", scope: homeScope, route: shellCommand},
	{name: "systems wifi power", description: "Set Wi-Fi power", arguments: "on|off", scope: homeScope, route: shellCommand},
	{name: "screenshot area", description: "Select an area to capture", scope: globalCommand, requires: screenshotRequired, route: shellCommand, operation: "area"},
	{name: "screenshot window", description: "Select a window to capture", scope: globalCommand, requires: screenshotRequired, route: shellCommand, operation: "window"},
	{name: "screenshot display", description: "Capture the display", scope: globalCommand, requires: screenshotRequired, route: shellCommand, operation: "display"},
	{name: "media", description: "Open the media player", scope: contextCommand, route: shellCommand},
	{name: "media play", description: "Resume playback", scope: contextCommand, route: shellCommand},
	{name: "media pause", description: "Pause playback", scope: contextCommand, route: shellCommand},
	{name: "media toggle", description: "Toggle playback", scope: contextCommand, route: shellCommand},
	{name: "media next", description: "Play the next track", scope: contextCommand, route: shellCommand},
	{name: "media previous", description: "Play the previous track", scope: contextCommand, route: shellCommand},
	{name: "tray", description: "Open the system tray", scope: homeScope, route: shellCommand},
	{name: "arcade", description: "Start the fleet arcade trial", scope: homeScope, route: shellCommand},
	{name: "command-center", description: "Open Command Center", scope: homeScope, route: shellCommand},
	{name: "lock", description: "Lock the host session", scope: homeScope, requires: nestedHostRequired},
	{name: "terminal", description: "Open a Ghostty terminal", scope: globalCommand},
	{name: "files", description: "Open COSMIC Files", scope: globalCommand},
	{name: "help", description: "Browse commands, usage and scope", arguments: "command?", scope: globalCommand, route: catalogCommand},
}

func (spec commandSpec) available(ctx commandContext) bool {
	if spec.scope == homeScope && ctx.inNode || spec.scope == nodeCommand && !ctx.inNode ||
		spec.route == windowCommand && !ctx.windowActions {
		return false
	}
	switch spec.requires {
	case screenshotRequired:
		return ctx.screenshot
	case nestedHostRequired:
		return !ctx.nativeSession
	case namedNodeIfInside:
		return !ctx.inNode || ctx.node != ""
	default:
		return true
	}
}

func lookupCommand(name string) (commandSpec, bool) {
	for _, spec := range commandRegistry {
		if spec.name == name {
			return spec, true
		}
	}
	return commandSpec{}, false
}

func (spec commandSpec) argumentList() []string {
	if spec.arguments == "" {
		return nil
	}
	return strings.Split(spec.arguments, ",")
}

type commandExecutor func(name string, args []string, ctx commandContext, done func(error))

var desktopEntryID = regexp.MustCompile(`^[^/\\\p{C}]+\.desktop$`)

// executeCommand is independent of the palette, key bindings and board widgets.
// Completion gets the operation's error once, including for an asynchronous reply.
func executeCommand(name string, args []string, ctx commandContext, run commandExecutor, done func(error)) {
	spec, found := lookupCommand(name)
	switch {
	case !found:
		done(fmt.Errorf("Unknown command %q.", name))
	case !spec.available(ctx):
		done(fmt.Errorf("Command %q is unavailable in this view.", name))
	case spec.confirmation != "" && !ctx.confirmed:
		done(errors.New("Confirm this command before running it."))
	default:
		if err := spec.validate(args, ctx); err != nil {
			done(err)
			return
		}
		// The original shorthand and its discoverable named form use the
		// same executor and slot validation.
		if name == "nodes" {
			name = "nodes number"
		}
		run(name, args, ctx, done)
	}
}

func (spec commandSpec) validate(args []string, ctx commandContext) error {
	params := spec.argumentList()
	required := len(params)
	for required > 0 && strings.HasSuffix(params[required-1], "?") {
		required--
	}
	if len(args) < required || len(args) > len(params) {
		return fmt.Errorf("Use /%s.", spec.usage())
	}
	for i, value := range args {
		param := strings.TrimSuffix(params[i], "?")
		switch {
		case strings.Contains(param, "|"):
			if !slices.Contains(strings.Split(param, "|"), value) {
				return fmt.Errorf("Choose %s.", strings.ReplaceAll(param, "|", ", "))
			}
		case param == "name" || param == "node":
			if !domainipc.ValidNodeName(value) {
				return errors.New("Use 1–32 letters, digits, hyphens or underscores for a Node name.")
			}
		case param == "slot" || param == "node-or-slot":
			if len(value) != 1 || value[0] < '1' || value[0] > '9' {
				return errors.New("Use a Node number from 1 to 9.")
			}
			if value == "1" && !ctx.defaultNode {
				return errors.New("The Default Node is disabled.")
			}
		case param == "percent":
			level, err := strconv.Atoi(value)
			if err != nil || level < 0 || level > 100 {
				return errors.New("Use a percentage from 0 to 100.")
			}
		case param == "window":
			id, err := strconv.ParseUint(value, 10, 64)
			if err != nil || id == 0 {
				return errors.New("Choose a live window.")
			}
		case param == "app":
			if !desktopEntryID.MatchString(value) {
				return errors.New("Choose an installed desktop entry.")
			}
		}
	}
	return nil
}

func (spec commandSpec) usage() string {
	var usage strings.Builder
	usage.WriteString(spec.name)
	for _, arg := range spec.argumentList() {
		if arg == "node-or-slot" {
			arg = "slot"
		}
		if strings.HasSuffix(arg, "?") {
			fmt.Fprintf(&usage, " [%s]", strings.TrimSuffix(arg, "?"))
		} else {
			fmt.Fprintf(&usage, " <%s>", arg)
		}
	}
	return usage.String()
}
