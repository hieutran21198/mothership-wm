package main

import (
	"sort"

	"mothership-wm/internal/domainipc"
)

// trayAttentionNodes returns the named Nodes that own at least one System
// Tray item in NeedsAttention, given the items' registering processes. It
// uses the Node Volume ownership rule: the process, or its nearest ancestor
// with a live window, must belong to exactly one Node. Default Node, shared
// and unidentified processes mark none.
func trayAttentionNodes(pids []int, windows []domainipc.Window, parent func(int) int) []string {
	if len(pids) == 0 {
		return nil
	}
	owners := audioOwners(windows)
	seen := make(map[string]bool)
	var names []string
	for _, pid := range pids {
		_, node := audioOwnerForProcess(owners, pid, parent)
		if node == "" || node == defaultAudioNode || seen[node] {
			continue
		}
		seen[node] = true
		names = append(names, node)
	}
	sort.Strings(names)
	return names
}
