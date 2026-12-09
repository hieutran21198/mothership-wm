// Package command is the registry of user-invocable Mothership commands.
// Slash, key bindings, shell controls, desktopd and external agents share
// these names, arguments, scopes and access rules. It has no UI dependency;
// the part that owns an operation executes it.
package command

import (
	"errors"
	"fmt"
	"regexp"
	"slices"
	"strconv"
	"strings"

	"mothership-wm/internal/domainipc"
)

type Scope string

const (
	Global      Scope = "Global"
	Home        Scope = "Home"
	Node        Scope = "Node"
	CurrentView Scope = "Current view"
)

// Route names the part that executes a command.
type Route uint8

const (
	Domain Route = iota
	Shell
	Window
	Catalog
)

type Requirement uint8

const (
	NoRequirement Requirement = iota
	ScreenshotRequired
	NestedHostRequired
	NamedNodeIfInside
	CoordinatorPreviewRequired
)

// Access is what a caller other than the human needs before a command runs
// for it. The zero value keeps a new command human-only until it is classified.
type Access uint8

const (
	// HumanOnly opens or steers a surface for the person at the seat.
	HumanOnly Access = iota
	// NodeAccess acts inside one Node and leaves the shown view alone.
	NodeAccess
	// FleetAccess changes the Node catalog or which Node holds a window.
	FleetAccess
	// ViewAccess changes what the human sees or which window takes keys.
	ViewAccess
	// SystemAccess changes machine-wide state.
	SystemAccess
)

func (a Access) String() string {
	switch a {
	case NodeAccess:
		return "node"
	case FleetAccess:
		return "fleet"
	case ViewAccess:
		return "view"
	case SystemAccess:
		return "system"
	default:
		return "human"
	}
}

// Context is the acknowledged view a command runs against.
type Context struct {
	InNode, Confirmed                                     bool
	Node, Session                                         string
	Screenshot, DefaultNode, NativeSession, WindowActions bool
	CoordinatorPreview                                    bool
}

type Spec struct {
	Name, Description, Arguments string
	Scope                        Scope
	Requires                     Requirement
	Route                        Route
	// Operation is the command accepted by the WM, independent of the
	// command's public name. Confirmation is displayed by the caller.
	Operation, Confirmation string
	Access                  Access
}

var Registry = []Spec{
	{Name: "apps", Description: "Launch an installed app in the current view", Arguments: "app", Scope: Global, Access: NodeAccess},
	{Name: "nodes", Description: "Connect to a Node by name or number", Arguments: "node-or-slot", Scope: Global},
	{Name: "windows", Description: "Find and focus a window across Nodes", Arguments: "window", Scope: Global, Access: ViewAccess},
	{Name: "missions", Description: "Open the Mission Log", Scope: Home, Route: Shell},
	{Name: "missions clear", Description: "Clear all recorded Mission Log days", Scope: Home, Confirmation: "Clear all Mission Log history? Press Enter to confirm or Esc to cancel."},
	{Name: "systems", Description: "Open the Systems board", Scope: Home, Route: Shell},
	{Name: "notices", Description: "Open notices for the current view", Scope: CurrentView, Route: Shell},
	{Name: "notices mark-read", Description: "Mark notices read in the current scope", Scope: CurrentView},
	{Name: "notices clear", Description: "Clear notice history in the current scope", Scope: CurrentView, Confirmation: "Clear notice history? On Home this clears all sources. Press Enter to confirm or Esc to cancel."},
	{Name: "settings", Description: "Open settings for the current view", Scope: CurrentView, Route: Shell},
	{Name: "screenshot", Description: "Open the screenshot chooser", Scope: Global, Requires: ScreenshotRequired, Route: Shell},
	{Name: "calendar", Description: "Open the calendar", Scope: Home, Route: Shell},
	{Name: "telemetry", Description: "Open the CPU and memory readouts", Scope: Home, Route: Shell},
	{Name: "home", Description: "Return to Home", Scope: Global, Access: ViewAccess},
	{Name: "back", Description: "Return to the previous view", Scope: Global},
	{Name: "layout", Description: "Change the current Node layout", Arguments: "stack|float|flow|flow-horizontal|flow-vertical|stage|restore-flow", Scope: Node, Access: ViewAccess},
	{Name: "volume", Description: "Open the current Node's volume controls", Scope: Node, Route: Shell},
	{Name: "nodes connect", Description: "Connect to a Node by name or number", Arguments: "node-or-slot", Scope: Global, Access: ViewAccess},
	{Name: "nodes new", Description: "Create an empty Node", Arguments: "name", Scope: Home, Access: FleetAccess},
	{Name: "nodes rename", Description: "Rename a Node and retain its windows and loadout", Arguments: "node,name", Scope: Home, Access: FleetAccess},
	{Name: "nodes delete", Description: "Delete an empty Node", Arguments: "node", Scope: Home, Confirmation: "Delete %s? Press Enter to confirm or Esc to cancel.", Access: FleetAccess},
	{Name: "nodes force-delete", Description: "Delete a Node and keep its windows open on Home", Arguments: "node", Scope: Home, Confirmation: "Force delete %s? Its windows return to the Home map and stay open. Press Enter to confirm or Esc to cancel.", Access: FleetAccess},
	// A Node argument defaults to the Node the caller is in.
	{Name: "nodes launch", Description: "Launch missing apps from a Node's loadout", Arguments: "node?", Scope: Global, Requires: NamedNodeIfInside, Access: NodeAccess},
	{Name: "nodes silent", Description: "Control Silent running for a Node", Arguments: "off|notices|audio|toggle?,node?", Scope: Global, Access: NodeAccess},
	{Name: "nodes sleep", Description: "Put a Node into Cryosleep: freeze its apps until you enter it", Arguments: "node", Scope: Home},
	{Name: "nodes wake", Description: "Wake a Node from Cryosleep", Arguments: "node", Scope: Home},
	{Name: "nodes save-loadout", Description: "Save the current apps as a Node loadout", Arguments: "node?", Scope: Global, Requires: NamedNodeIfInside},
	{Name: "nodes clear-loadout", Description: "Clear a Node's saved loadout", Arguments: "node?", Scope: Global, Requires: NamedNodeIfInside},
	{Name: "nodes launch-on-entry", Description: "Set whether a Node launches its loadout on entry", Arguments: "on|off,node?", Scope: Global, Requires: NamedNodeIfInside},
	{Name: "windows next", Description: "Focus the next window in the current Node", Scope: Node, Access: ViewAccess},
	{Name: "windows move", Description: "Move a window to a Node and keep the current view", Arguments: "node,window", Scope: Global, Access: FleetAccess},
	{Name: "windows home", Description: "Return a window to the Home Inbox", Arguments: "window", Scope: Global, Access: FleetAccess},
	{Name: "windows previews", Description: "Open the Node's window preview tray", Scope: Node, Route: Shell},
	{Name: "windows close", Description: "Ask the focused or chosen window to close", Arguments: "window?", Scope: Node, Route: Window, Operation: "close", Access: ViewAccess},
	{Name: "windows minimize", Description: "Minimize the focused or chosen window", Arguments: "window?", Scope: Node, Route: Window, Operation: "minimize", Access: ViewAccess},
	{Name: "windows minimize-group", Description: "Minimize the focused or chosen window's group", Arguments: "window?", Scope: Node, Route: Window, Operation: "minimize-group", Access: ViewAccess},
	{Name: "windows restore", Description: "Restore and focus the chosen window", Arguments: "window", Scope: Node, Route: Window, Operation: "restore", Access: ViewAccess},
	{Name: "windows maximize", Description: "Toggle maximization for the focused or chosen window", Arguments: "window?", Scope: Node, Route: Window, Operation: "maximize", Access: ViewAccess},
	{Name: "windows float", Description: "Toggle floating for the focused or chosen window", Arguments: "window?", Scope: Node, Route: Window, Operation: "float", Access: ViewAccess},
	{Name: "windows pin", Description: "Pin the focused or chosen window", Arguments: "window?", Scope: Node, Route: Window, Operation: "pin", Access: ViewAccess},
	{Name: "windows unpin", Description: "Unpin the focused or chosen window", Arguments: "window?", Scope: Node, Route: Window, Operation: "unpin", Access: ViewAccess},
	{Name: "windows reorder", Description: "Reorder the focused window within Flow", Arguments: "left|right|up|down", Scope: Node, Route: Window, Access: ViewAccess},
	{Name: "settings display", Description: "Open display settings", Scope: Home, Route: Shell},
	{Name: "settings shortcuts", Description: "Open the shortcut editor", Scope: Home, Route: Shell},
	{Name: "settings rules", Description: "Open Window Rules to float chosen windows", Scope: CurrentView, Route: Shell},
	{Name: "settings fleet", Description: "Open Fleet Settings", Scope: Home, Route: Shell},
	{Name: "settings reload", Description: "Reload the saved Panel configuration", Scope: Home, Route: Shell},
	{Name: "systems sound", Description: "Open the Sound board", Scope: Home, Route: Shell},
	{Name: "systems bluetooth", Description: "Open Bluetooth controls", Scope: Home, Route: Shell},
	{Name: "systems scan", Description: "Scan for Bluetooth devices", Scope: Home, Route: Shell},
	{Name: "systems network", Description: "Open network controls", Scope: Home, Route: Shell},
	{Name: "systems wifi scan", Description: "Scan for Wi-Fi networks", Scope: Home, Route: Shell},
	{Name: "systems power", Description: "Open battery, brightness and Night watch", Scope: Home, Route: Shell},
	{Name: "muster", Description: "Open the Muster roll of the last session", Scope: Home, Route: Shell},
	{Name: "systems mute", Description: "Toggle output mute", Scope: Home, Route: Shell, Access: SystemAccess},
	{Name: "systems mic-mute", Description: "Toggle microphone mute", Scope: Home, Route: Shell, Access: SystemAccess},
	{Name: "systems volume", Description: "Set default output volume", Arguments: "percent", Scope: Home, Route: Shell},
	{Name: "systems mic-volume", Description: "Set default microphone volume", Arguments: "percent", Scope: Home, Route: Shell},
	{Name: "systems bluetooth power", Description: "Set Bluetooth power", Arguments: "on|off", Scope: Home, Route: Shell},
	{Name: "systems wifi power", Description: "Set Wi-Fi power", Arguments: "on|off", Scope: Home, Route: Shell},
	{Name: "screenshot area", Description: "Select an area to capture", Scope: Global, Requires: ScreenshotRequired, Route: Shell, Operation: "area"},
	{Name: "screenshot window", Description: "Select a window to capture", Scope: Global, Requires: ScreenshotRequired, Route: Shell, Operation: "window"},
	{Name: "screenshot display", Description: "Capture the display", Scope: Global, Requires: ScreenshotRequired, Route: Shell, Operation: "display"},
	{Name: "media", Description: "Open the media player", Scope: CurrentView, Route: Shell},
	{Name: "media play", Description: "Resume playback", Scope: CurrentView, Route: Shell, Access: SystemAccess},
	{Name: "media pause", Description: "Pause playback", Scope: CurrentView, Route: Shell, Access: SystemAccess},
	{Name: "media toggle", Description: "Toggle playback", Scope: CurrentView, Route: Shell, Access: SystemAccess},
	{Name: "media next", Description: "Play the next track", Scope: CurrentView, Route: Shell, Access: SystemAccess},
	{Name: "media previous", Description: "Play the previous track", Scope: CurrentView, Route: Shell, Access: SystemAccess},
	{Name: "tray", Description: "Open the system tray", Scope: Home, Route: Shell},
	{Name: "arcade", Description: "Start the fleet arcade trial", Scope: Home, Route: Shell},
	{Name: "theme", Description: "Open the theme switcher", Scope: Home, Route: Shell},
	{Name: "wallpaper", Description: "Open the wallpaper picker and slideshow settings", Scope: Home, Route: Shell},
	{Name: "wallpaper next", Description: "Advance to the next folder wallpaper", Scope: Global, Route: Shell, Operation: "next"},
	{Name: "wallpaper previous", Description: "Return to the previous folder wallpaper", Scope: Global, Route: Shell, Operation: "previous"},
	{Name: "wallpaper pause", Description: "Pause wallpaper slideshow rotation", Scope: Global, Route: Shell, Operation: "pause"},
	{Name: "wallpaper resume", Description: "Resume wallpaper slideshow rotation", Scope: Global, Route: Shell, Operation: "resume"},
	{Name: "comms", Description: "Talk to Mothership or inspect this Node's agent", Arguments: "text?", Scope: Global, Route: Shell, Requires: CoordinatorPreviewRequired},
	{Name: "lock", Description: "Lock the host session", Scope: Home, Requires: NestedHostRequired},
	{Name: "terminal", Description: "Open a Ghostty terminal", Scope: Global, Access: NodeAccess},
	{Name: "files", Description: "Open COSMIC Files", Scope: Global, Access: NodeAccess},
	{Name: "agents", Description: "Go to a connected agent's window", Arguments: "agent", Scope: Global},
	{Name: "agents approve", Description: "Approve an agent's pending request", Arguments: "agent", Scope: Global},
	{Name: "agents deny", Description: "Deny an agent's pending request", Arguments: "agent", Scope: Global},
	{Name: "agents answer", Description: "Answer an agent's question", Arguments: "agent,text", Scope: Global},
	{Name: "agents tell", Description: "Send a goal or guidance to an agent", Arguments: "agent,text", Scope: Global},
	{Name: "agents stop", Description: "Ask an agent to stop its current work", Arguments: "agent", Scope: Global},
	{Name: "agents resume", Description: "Tell an interrupted agent to continue", Arguments: "agent", Scope: Global},
	{Name: "agents attach", Description: "Give an agent a Node to work in", Arguments: "agent,node", Scope: Global},
	{Name: "agents detach", Description: "Release an agent from its Node", Arguments: "agent", Scope: Global},
	{Name: "agents disconnect", Description: "End an agent's Mothership session", Arguments: "agent", Scope: Global, Confirmation: "Disconnect %s? Its session ends and its open request is cancelled. Press Enter to confirm or Esc to cancel."},
	{Name: "help", Description: "Browse commands, usage and scope", Arguments: "command?", Scope: Global, Route: Catalog},
}

func (spec Spec) Available(ctx Context) bool {
	if spec.Scope == Home && ctx.InNode || spec.Scope == Node && !ctx.InNode ||
		spec.Route == Window && !ctx.WindowActions {
		return false
	}
	switch spec.Requires {
	case ScreenshotRequired:
		return ctx.Screenshot
	case NestedHostRequired:
		return !ctx.NativeSession
	case NamedNodeIfInside:
		return !ctx.InNode || ctx.Node != ""
	case CoordinatorPreviewRequired:
		return ctx.CoordinatorPreview && (!ctx.InNode || ctx.Node != "")
	default:
		return true
	}
}

func Lookup(name string) (Spec, bool) {
	for _, spec := range Registry {
		if spec.Name == name {
			return spec, true
		}
	}
	return Spec{}, false
}

func (spec Spec) ArgumentList() []string {
	if spec.Arguments == "" {
		return nil
	}
	return strings.Split(spec.Arguments, ",")
}

// Arg is one typed argument, as desktopd publishes it.
type Arg = domainipc.CommandArg

// Args describes the arguments for clients that do not parse Slash syntax.
func (spec Spec) Args() []Arg {
	var out []Arg
	for _, raw := range spec.ArgumentList() {
		arg := Arg{Optional: strings.HasSuffix(raw, "?")}
		raw = strings.TrimSuffix(raw, "?")
		switch {
		case strings.Contains(raw, "|"):
			arg.Name, arg.Type, arg.Choices = "choice", "choice", strings.Split(raw, "|")
		case raw == "node-or-slot":
			arg.Name, arg.Type = "node", "node"
		default:
			arg.Name, arg.Type = raw, raw
		}
		out = append(out, arg)
	}
	return out
}

// NodeArgument returns the Node a command names in its arguments, or "".
// A caller that authorizes by Node must use it, not the caller's own Node.
func (spec Spec) NodeArgument(args []string) string {
	for i, raw := range spec.ArgumentList() {
		if strings.TrimSuffix(raw, "?") == "node" && i < len(args) {
			return args[i]
		}
	}
	return ""
}

type Executor func(name string, args []string, ctx Context, done func(error))

var desktopEntryID = regexp.MustCompile(`^[^/\\\p{C}]+\.desktop$`)

// Execute is independent of the palette, key bindings and board widgets.
// Completion gets the operation's error once, including for an asynchronous reply.
func Execute(name string, args []string, ctx Context, run Executor, done func(error)) {
	spec, found := Lookup(name)
	switch {
	case !found:
		done(fmt.Errorf("Unknown command %q.", name))
	case !spec.Available(ctx):
		done(fmt.Errorf("Command %q is unavailable in this view.", name))
	case spec.Confirmation != "" && !ctx.Confirmed:
		done(errors.New("Confirm this command before running it."))
	default:
		if err := spec.Validate(args, ctx); err != nil {
			done(err)
			return
		}
		// The shorthand and its named form use the same executor.
		if name == "nodes" {
			name = "nodes connect"
		}
		run(name, args, ctx, done)
	}
}

// MaxText bounds a free-text argument such as an answer to an agent.
const MaxText = 480

func (spec Spec) Validate(args []string, ctx Context) error {
	params := spec.ArgumentList()
	required := len(params)
	for required > 0 && strings.HasSuffix(params[required-1], "?") {
		required--
	}
	if len(args) < required || len(args) > len(params) {
		return fmt.Errorf("Use /%s.", spec.Usage())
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
		case param == "node-or-slot":
			// The executor resolves a name first, then a shortcut number.
			if !domainipc.ValidNodeName(value) {
				return errors.New("Use a Node name or a number from 1 to 9.")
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
		case param == "agent":
			if !domainipc.ValidAgentID(value) {
				return errors.New("Choose a connected agent.")
			}
		case param == "text":
			if strings.TrimSpace(value) == "" || len(value) > MaxText {
				return fmt.Errorf("Write up to %d bytes of text.", MaxText)
			}
		}
	}
	return nil
}

func (spec Spec) Usage() string {
	var usage strings.Builder
	usage.WriteString(spec.Name)
	for _, arg := range spec.ArgumentList() {
		if arg == "node-or-slot" {
			arg = "node"
		}
		if strings.HasSuffix(arg, "?") {
			fmt.Fprintf(&usage, " [%s]", strings.TrimSuffix(arg, "?"))
		} else {
			fmt.Fprintf(&usage, " <%s>", arg)
		}
	}
	return usage.String()
}
