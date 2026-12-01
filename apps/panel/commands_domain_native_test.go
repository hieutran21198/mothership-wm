//go:build linux && cgo && panel

package main

import (
	"net"
	"path/filepath"
	"testing"
	"time"

	"mothership-wm/internal/domainipc"
)

func TestDomainCommandsSendExistingDesktopRequests(t *testing.T) {
	path := filepath.Join(t.TempDir(), "desktop.sock")
	listener, err := net.ListenUnix("unixpacket", &net.UnixAddr{Name: path, Net: "unixpacket"})
	if err != nil {
		t.Fatal(err)
	}
	defer listener.Close()
	previous := active
	defer func() { active = previous }()
	active = &controller{
		ctx: t.Context(), path: path, online: true, show: func(view) {},
		state: domainipc.Snapshot{
			WMReady: true, Session: "test-session",
			Selection:    domainipc.Selection{State: "acknowledged", Domain: "Dev", Mode: domainipc.Stage},
			NodeProfiles: []domainipc.NodeProfile{{Domain: "Review", Shortcut: 4}},
		},
	}
	requests := make(chan domainipc.Request, 1)
	go func() {
		defer close(requests)
		for {
			conn, err := listener.AcceptUnix()
			if err != nil {
				return
			}
			packet, err := domainipc.Read(conn)
			if err != nil {
				conn.Close()
				return
			}
			req, err := domainipc.Decode[domainipc.Request]([]byte(packet))
			if err != nil {
				conn.Close()
				return
			}
			requests <- req
			reply := domainipc.Response{ID: req.ID}
			if req.Method == domainipc.FocusWindowMethod {
				reply.Error = &domainipc.Failure{Message: "unknown Window ID"}
			}
			_ = domainipc.WriteJSON(conn, reply)
			conn.Close()
		}
	}()
	ctx := commandContext{InNode: true, Node: "Dev", Session: "test-session"}
	cases := []struct {
		name, method, body, message string
		args                        []string
	}{
		{name: "nodes", args: []string{"4"}, method: domainipc.FocusMethod, body: `{"domain":"Review"}`},
		{name: "windows move", args: []string{"Review", "7"}, method: domainipc.AssignMethod, body: `{"session":"test-session","window_id":7,"domain":"Review"}`},
		{name: "windows home", args: []string{"7"}, method: domainipc.UnassignMethod, body: `{"session":"test-session","window_id":7}`},
		{name: "node layout", args: []string{"flow"}, method: domainipc.LayoutMethod, body: `{"domain":"Dev","mode":"flow"}`},
		{name: "node layout", args: []string{"restore-flow"}, method: domainipc.LayoutMethod, body: `{"domain":"Dev","mode":"flow","restore_flow":true}`},
		{name: "windows", args: []string{"8"}, method: domainipc.FocusWindowMethod, body: `{"session":"test-session","window_id":8}`, message: "Window closed."},
	}
	for _, tc := range cases {
		t.Run(tc.name, func(t *testing.T) {
			finished := make(chan error, 1)
			executeCommand(tc.name, tc.args, ctx, dispatchPanelCommand, func(err error) { finished <- err })
			select {
			case err := <-finished:
				if (err == nil && tc.message != "") || (err != nil && err.Error() != tc.message) {
					t.Fatalf("completion error = %v, want %q", err, tc.message)
				}
			case <-time.After(2 * time.Second):
				t.Fatal("command did not complete")
			}
			select {
			case request := <-requests:
				if request.Method != tc.method || string(request.Body) != tc.body {
					t.Fatalf("request = %q %s, want %q %s", request.Method, request.Body, tc.method, tc.body)
				}
			default:
				t.Fatal("command sent no request")
			}
			if got := notificationSnapshot().Selection.Domain; got != ctx.Node {
				t.Fatalf("command reply changed selection to %q without a subscription update", got)
			}
		})
	}
}
