// Package transmit carries the Transmit picker request from the ScreenCast
// portal backend's chooser command to the Panel. It never carries frames.
//
// xdg-desktop-portal-wlr runs the chooser with one candidate per line on
// stdin ("Monitor: <connector> <description>" or "Window: <title>
// (<identifier>)") and reads back the chosen line; an empty answer cancels.
package transmit

import (
	"context"
	"encoding/json"
	"errors"
	"net"
	"strings"
	"time"

	"mothership-wm/internal/domainipc"
)

// Socket is the Panel's private picker socket in the session runtime dir.
const Socket = "mothership-transmit.sock"

// BackendEnv names the ScreenCast backend's PID for the Panel's peer check.
const BackendEnv = "MOTHERSHIP_TRANSMIT_BACKEND_PID"

// Timeout bounds a pick; the Panel closes the picker before it.
const Timeout = 65 * time.Second

type Kind string

const (
	Display Kind = "display"
	Window  Kind = "window"
)

// Source is one candidate offered by the backend, with its original line.
type Source struct {
	Line       string `json:"line"`
	Kind       Kind   `json:"kind"`
	Connector  string `json:"connector,omitempty"`
	Detail     string `json:"detail,omitempty"`
	Title      string `json:"title,omitempty"`
	Identifier string `json:"identifier,omitempty"`
}

// Parse reads the backend's candidate lines. Unknown lines are skipped.
func Parse(lines []string) []Source {
	var out []Source
	for _, line := range lines {
		line = strings.TrimRight(line, "\r\n")
		switch {
		case strings.HasPrefix(line, "Monitor: "):
			rest := strings.TrimPrefix(line, "Monitor: ")
			name, detail, _ := strings.Cut(rest, " ")
			if name != "" {
				out = append(out, Source{Line: line, Kind: Display, Connector: name, Detail: strings.TrimSpace(detail)})
			}
		case strings.HasPrefix(line, "Window: ") && strings.HasSuffix(line, ")"):
			rest := strings.TrimPrefix(line, "Window: ")
			open := strings.LastIndex(rest, " (")
			if open < 0 {
				continue
			}
			id := rest[open+2 : len(rest)-1]
			if id == "" {
				continue
			}
			out = append(out, Source{Line: line, Kind: Window, Title: rest[:open], Identifier: id})
		}
	}
	return out
}

type request struct {
	Sources []Source `json:"sources"`
}

type reply struct {
	Choice string `json:"choice,omitempty"`
	Error  string `json:"error,omitempty"`
}

// Pick asks the Panel at path to choose one of sources. It returns the
// chosen line, or "" when the user cancelled.
func Pick(ctx context.Context, path string, sources []Source) (string, error) {
	ctx, cancel := context.WithTimeout(ctx, Timeout)
	defer cancel()
	conn, err := domainipc.Dial(ctx, path)
	if err != nil {
		return "", errors.New("the Mothership Transmit picker is unavailable")
	}
	defer conn.Close()
	stop := context.AfterFunc(ctx, func() { _ = conn.Close() })
	defer stop()
	data, err := json.Marshal(request{Sources: sources})
	if err != nil {
		return "", err
	}
	if err := domainipc.Write(conn, string(data)); err != nil {
		return "", errors.New("could not reach the Transmit picker")
	}
	_ = conn.SetReadDeadline(time.Now().Add(Timeout))
	packet, err := domainipc.Read(conn)
	if err != nil {
		return "", errors.New("the Transmit picker did not answer")
	}
	var r reply
	if err := json.Unmarshal([]byte(packet), &r); err != nil {
		return "", err
	}
	if r.Error != "" {
		return "", errors.New(r.Error)
	}
	return r.Choice, nil
}

// Request decodes a picker request on the Panel side.
func Request(packet string) ([]Source, error) {
	var r request
	if err := json.Unmarshal([]byte(packet), &r); err != nil {
		return nil, err
	}
	return r.Sources, nil
}

// Answer writes the Panel's answer: a chosen line, "" to cancel, or an error.
func Answer(conn *net.UnixConn, choice string, err error) error {
	r := reply{Choice: choice}
	if err != nil {
		r.Error = err.Error()
	}
	data, _ := json.Marshal(r)
	return domainipc.Write(conn, string(data))
}
