package domainipc

import "embed"

// ContractSources is the desktopd client contract as compiled into this
// build. The session launcher refuses a replacement Panel whose contract
// differs from the running desktopd.
//
//go:embed client_protocol.go agent_protocol.go coordinator_preview.go socket.go shortcuts.go
var ContractSources embed.FS
