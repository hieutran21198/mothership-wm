package main

import (
	"encoding/json"
	"fmt"
	"slices"
	"strconv"
	"strings"
	"time"
)

// Privacy lamp: which apps capture the microphone or a camera. The Panel
// only reads PipeWire state; see docs/software-knowledges/flows/show-privacy-lamp.md.

const (
	captureMic = 1 << iota
	captureCam
)

// capture is one live capture stream, before grouping by app.
type capture struct {
	App  string
	Kind int
	PID  int // the capturing process, or 0 when PipeWire does not say
}

// captureGroup is one app with every kind it captures.
type captureGroup struct {
	App   string
	Kinds int
	since time.Time
}

// statusItem is one line of the Status slot.
type statusItem struct{ Label, App string }

type pactlSourceOutput struct {
	Source     int               `json:"source"`
	Corked     bool              `json:"corked"`
	Properties map[string]string `json:"properties"`
}

type pactlSource struct {
	Index      int               `json:"index"`
	Name       string            `json:"name"`
	MonitorOf  string            `json:"monitor_of_sink"`
	Properties map[string]string `json:"properties"`
}

// captureEvent reports whether a `pactl subscribe` line can change which
// streams record: a source-output event, or a source or server change.
func captureEvent(line string) bool {
	for _, kind := range []string{" on source-output #", " on source #", " on server"} {
		if strings.Contains(line, kind) {
			return true
		}
	}
	return false
}

// micCaptures turns `pactl --format=json list source-outputs` and `list
// sources` into microphone captures. Corked streams, any capture of a sink
// monitor (the Panel's music bass and spectrum readers) and streams owned
// by the Panel's own processes do not count.
func micCaptures(rawOutputs, rawSources []byte, own func(pid int) bool) ([]capture, error) {
	var outputs []pactlSourceOutput
	var sources []pactlSource
	if err := json.Unmarshal(rawOutputs, &outputs); err != nil {
		return nil, err
	}
	if err := json.Unmarshal(rawSources, &sources); err != nil {
		return nil, err
	}
	monitor := map[int]bool{}
	for _, s := range sources {
		monitor[s.Index] = s.Properties["device.class"] == "monitor" ||
			(s.MonitorOf != "" && s.MonitorOf != "n/a") || strings.HasSuffix(s.Name, ".monitor")
	}
	var out []capture
	for _, o := range outputs {
		p := o.Properties
		if o.Corked || p["pulse.corked"] == "true" || monitor[o.Source] || p["stream.capture.sink"] == "true" {
			continue
		}
		pid, _ := strconv.Atoi(p["application.process.id"])
		if pid > 0 && own != nil && own(pid) {
			continue
		}
		out = append(out, capture{App: captureApp(p["application.name"], p["application.process.binary"]), Kind: captureMic, PID: pid})
	}
	return out, nil
}

func captureApp(name, binary string) string {
	if s := oneLine(name); s != "" {
		return s
	}
	if s := oneLine(binary); s != "" {
		return s
	}
	return "Unknown app"
}

// pwObject is one object of `pw-dump --monitor`. A null info removes it.
type pwObject struct {
	ID   int     `json:"id"`
	Type string  `json:"type"`
	Info *pwInfo `json:"info"`
}

type pwInfo struct {
	Props      map[string]any `json:"props"`
	State      string         `json:"state"`
	OutputNode int            `json:"output-node-id"`
	InputNode  int            `json:"input-node-id"`
}

// pwGraph keeps the nodes, links and clients the camera check needs.
type pwGraph map[int]pwObject

func pwKind(t string) string {
	return t[strings.LastIndexByte(t, ':')+1:]
}

// apply merges one pw-dump batch and reports whether a node, link or
// client changed, so parameter-only updates cost no recompute.
func (g pwGraph) apply(batch []pwObject) bool {
	touched := false
	for _, o := range batch {
		if o.Info == nil {
			if _, ok := g[o.ID]; ok {
				delete(g, o.ID)
				touched = true
			}
			continue
		}
		switch pwKind(o.Type) {
		case "Node", "Link", "Client":
			g[o.ID] = o
			touched = true
		}
	}
	return touched
}

func pwProp(o pwObject, key string) string {
	if o.Info == nil {
		return ""
	}
	switch v := o.Info.Props[key].(type) {
	case string:
		return v
	case float64:
		return strconv.FormatFloat(v, 'f', -1, 64)
	case bool:
		return strconv.FormatBool(v)
	}
	return ""
}

// pwCamera reports whether a node is a camera source rather than another
// video source such as a screen cast.
func pwCamera(o pwObject) bool {
	if pwKind(o.Type) != "Node" || pwProp(o, "media.class") != "Video/Source" {
		return false
	}
	api, name := pwProp(o, "device.api"), pwProp(o, "node.name")
	return api == "v4l2" || api == "libcamera" || pwProp(o, "media.role") == "Camera" ||
		strings.HasPrefix(name, "v4l2_") || strings.HasPrefix(name, "libcamera_")
}

// cameraCaptures lists the consumers of every active link out of a camera.
func (g pwGraph) cameraCaptures(own func(pid int) bool) []capture {
	var out []capture
	for _, link := range g {
		if pwKind(link.Type) != "Link" || link.Info.State != "active" {
			continue
		}
		if src, ok := g[link.Info.OutputNode]; !ok || !pwCamera(src) {
			continue
		}
		sink, ok := g[link.Info.InputNode]
		if !ok {
			continue
		}
		name, binary, pid := pwProp(sink, "application.name"), pwProp(sink, "application.process.binary"),
			pwProp(sink, "application.process.id")
		if client, ok := g[atoi(pwProp(sink, "client.id"))]; ok && pwKind(client.Type) == "Client" {
			if name == "" {
				name = pwProp(client, "application.name")
			}
			if binary == "" {
				binary = pwProp(client, "application.process.binary")
			}
			if pid == "" {
				pid = pwProp(client, "application.process.id")
			}
		}
		n, _ := strconv.Atoi(pid)
		if n > 0 && own != nil && own(n) {
			continue
		}
		out = append(out, capture{App: captureApp(name, binary), Kind: captureCam, PID: n})
	}
	slices.SortFunc(out, func(a, b capture) int { return strings.Compare(a.App, b.App) })
	return out
}

func atoi(s string) int {
	n, err := strconv.Atoi(s)
	if err != nil {
		return -1
	}
	return n
}

// captureTracker remembers when each app started capturing, so the newest
// app comes first and only a newly capturing app rings the lamp.
type captureTracker struct{ since map[string]time.Time }

func (t *captureTracker) groups(caps []capture, now time.Time) (groups []captureGroup, started bool) {
	if t.since == nil {
		t.since = map[string]time.Time{}
	}
	kinds := map[string]int{}
	for _, c := range caps {
		kinds[c.App] |= c.Kind
	}
	for app := range t.since {
		if kinds[app] == 0 {
			delete(t.since, app)
		}
	}
	for app, k := range kinds {
		since, ok := t.since[app]
		if !ok {
			since, started = now, true
			t.since[app] = since
		}
		groups = append(groups, captureGroup{App: app, Kinds: k, since: since})
	}
	slices.SortFunc(groups, func(a, b captureGroup) int {
		if c := b.since.Compare(a.since); c != 0 {
			return c
		}
		return strings.Compare(a.App, b.App)
	})
	return groups, started
}

func captureLabel(kinds int) string {
	switch kinds {
	case captureMic:
		return "MIC"
	case captureCam:
		return "CAM"
	}
	return "MIC + CAM"
}

func captureWords(kinds int) string {
	switch kinds {
	case captureMic:
		return "Microphone"
	case captureCam:
		return "Camera"
	}
	return "Microphone and camera"
}

// statusItems fits the groups into the slot's two lines; a third app and
// beyond collapse into "+N apps" with their kinds combined.
func statusItems(groups []captureGroup) []statusItem {
	var items []statusItem
	for i, g := range groups {
		if i == 1 && len(groups) > 2 {
			kinds := 0
			for _, rest := range groups[1:] {
				kinds |= rest.Kinds
			}
			return append(items, statusItem{captureLabel(kinds), fmt.Sprintf("+%d apps", len(groups)-1)})
		}
		items = append(items, statusItem{captureLabel(g.Kinds), g.App})
	}
	return items
}

// statusSpeech names every kind and app, collapsed or not. Home adds the
// slot's action; a Node's slot is read-only.
func statusSpeech(groups []captureGroup, home bool) string {
	parts := make([]string, 0, len(groups)+1)
	for _, g := range groups {
		parts = append(parts, captureWords(g.Kinds)+" in use by "+g.App+".")
	}
	if home && len(parts) > 0 {
		parts = append(parts, "Open Systems.")
	}
	return strings.Join(parts, " ")
}

// systemsCaptureLine is the Systems board's note beside Input: the apps in
// use, or why a capture watch cannot run.
func systemsCaptureLine(groups []captureGroup, cameraFailure string) string {
	if len(groups) == 0 {
		if cameraFailure != "" {
			return "Camera watch unavailable: " + cameraFailure
		}
		return ""
	}
	parts := make([]string, 0, len(groups))
	for _, g := range groups {
		parts = append(parts, g.App+" ("+strings.ToLower(captureWords(g.Kinds))+")")
	}
	return "In use by " + strings.Join(parts, ", ")
}

// statusPost formats the slot state for home-panel.c: tab separated, one
// record per line.
func statusPost(groups []captureGroup, ring bool) string {
	var b strings.Builder
	fmt.Fprintf(&b, "ring\t%d\n", btoi(ring && len(groups) > 0))
	for _, it := range statusItems(groups) {
		fmt.Fprintf(&b, "item\t%s\t%s\n", it.Label, oneLine(it.App))
	}
	fmt.Fprintf(&b, "home\t%s\nnode\t%s\n", oneLine(statusSpeech(groups, true)), oneLine(statusSpeech(groups, false)))
	return b.String()
}
