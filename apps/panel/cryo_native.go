//go:build linux && cgo && panel

package main

import "C"

import (
	"errors"
	"sync/atomic"

	"mothership-wm/internal/domainipc"
)

// audibleNodes holds the named Nodes with a playing stream, from the last
// comms sample. A frozen stream underruns, so Cryosleep refuses them.
var audibleNodes atomic.Value // map[string]bool

// cryoRefusal is the Panel's part of the Cryosleep check; desktopd checks
// the shown Node, agents and shared apps
// (docs/software-knowledges/flows/run-node-reactor-and-cryosleep.md).
func cryoRefusal(node string) error {
	if _, running := loadoutRunning.Load(node); running {
		return errors.New(node + " is still launching its loadout.")
	}
	if playing, _ := audibleNodes.Load().(map[string]bool); playing[node] {
		return errors.New(node + " is playing audio. Pause it before Cryosleep.")
	}
	return nil
}

func sleepPanelNode(node string, done func(error)) {
	if err := cryoRefusal(node); err != nil {
		done(err)
		return
	}
	active.submitCommand(domainipc.NodeSleepMethod, domainipc.DomainBody{Domain: node}, 0, func(err error) {
		if err == nil {
			panelNotice(node + " is in Cryosleep.")
		}
		done(err)
	})
}

func wakePanelNode(node string, done func(error)) {
	active.submitCommand(domainipc.NodeWakeMethod, domainipc.DomainBody{Domain: node}, 0, done)
}

//export panelCryoNode
func panelCryoNode(name *C.char, wake C.int) {
	command := "nodes sleep"
	if wake != 0 {
		command = "nodes wake"
	}
	submitPanelCommand(command, []string{C.GoString(name)}, func(err error) {
		if err != nil {
			onGTK(func() { panelNotice(err.Error()) })
		}
	})
}
