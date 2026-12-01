package main

import "mothership-wm/internal/command"

// The registry, its validation and the execution boundary live in
// internal/command, shared with desktopd and external agents. These names
// keep the Panel's adapters short.
type (
	commandContext  = command.Context
	commandSpec     = command.Spec
	commandExecutor = command.Executor
)

const (
	globalCommand  = command.Global
	homeScope      = command.Home
	nodeCommand    = command.Node
	contextCommand = command.CurrentView

	domainCommand  = command.Domain
	shellCommand   = command.Shell
	windowCommand  = command.Window
	catalogCommand = command.Catalog
)

var commandRegistry = command.Registry

func lookupCommand(name string) (commandSpec, bool) { return command.Lookup(name) }

// executeCommand is independent of the palette, key bindings and board widgets.
// Completion gets the operation's error once, including for an asynchronous reply.
func executeCommand(name string, args []string, ctx commandContext, run commandExecutor, done func(error)) {
	command.Execute(name, args, ctx, run, done)
}
