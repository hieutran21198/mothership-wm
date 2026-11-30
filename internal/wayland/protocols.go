// Package wayland carries the private Wayland protocols shared by the WM
// and the Panel. The session launcher compares them before it replaces a
// running Panel with a candidate build.
package wayland

import "embed"

//go:embed *.xml
var Protocols embed.FS
