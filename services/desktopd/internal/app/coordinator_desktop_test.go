package app

import (
	"context"
	"encoding/json"
	"path/filepath"
	"slices"
	"strings"
	"testing"

	"mothership-wm/internal/domainipc"
	"mothership-wm/services/desktopd/internal/agentprovider"
	"mothership-wm/services/desktopd/internal/domain"
)

func TestHomeDesktopUsesExactCommsApproval(t *testing.T) {
	ctx, cancel := context.WithCancel(context.Background())
	defer cancel()
	runtime := make(coordinatorTestProvider, 1)
	s := New([]domain.Node{{Name: "Media", CreatedAt: 31}}, nil, nil)
	wm := s.Connect("first-session")
	s.Ready(wm, true)
	calls := make(chan domainipc.ShellRun, 4)
	s.UseCoordinatorDesktop(func(run domainipc.ShellRun) error { calls <- run; return nil })
	config := CoordinatorConfig{Providers: []CoordinatorProvider{
		{PreviewProvider: domainipc.PreviewProvider{ID: "codex", Available: true}, Runtime: runtime},
	}}
	if err := s.UseCoordinatorProviders(ctx, filepath.Join(t.TempDir(), "journal.json"), config); err != nil {
		t.Fatal(err)
	}
	f := &previewFixture{t: t, service: s}
	f.command(domainipc.PreviewCommand{Op: "say", Key: "open-browser", Text: "Open Brave in Media."})
	home := runtime.next(t)
	state, err := home.request.CallTool(home.ctx, "desktop_state", json.RawMessage(`{}`))
	if err != nil || !strings.Contains(state, `"view":"Home"`) || !strings.Contains(state, `"nodes":["Media"]`) {
		t.Fatalf("desktop state: %s, %v", state, err)
	}
	list, err := home.request.CallTool(home.ctx, "desktop_commands", json.RawMessage(`{}`))
	if err != nil || !strings.Contains(list, `"name":"apps"`) || !strings.Contains(list, `"name":"media play"`) ||
		strings.Contains(list, `agents approve`) {
		t.Fatalf("desktop commands: %s, %v", list, err)
	}
	home.tool(t, "desktop_run", `{"command":"agents approve","args":["codex-1"]}`, false)
	home.tool(t, "desktop_run", `{"command":"apps","args":["/tmp/fake.desktop"]}`, false)

	type toolResult struct {
		text string
		err  error
	}
	request := func() (<-chan toolResult, uint64) {
		t.Helper()
		result := make(chan toolResult, 1)
		go func() {
			text, err := home.request.CallTool(home.ctx, "desktop_run", json.RawMessage(`{"command":"apps","args":["brave-browser.desktop"],"node":"Media"}`))
			result <- toolResult{text, err}
		}()
		view := coordinatorWait(t, s, domainipc.PreviewQuery{Conversation: true}, func(v domainipc.PreviewView) bool { return v.Pending != nil })
		if !strings.Contains(view.Pending.Summary, `apps in Node Media with ["brave-browser.desktop"]`) || len(calls) != 0 {
			t.Fatalf("approval did not fence the exact action: %+v", view.Pending)
		}
		return result, view.Pending.ID
	}

	denied, id := request()
	f.command(domainipc.PreviewCommand{Op: "provider.deny", Request: id})
	if result := <-denied; result.err != nil || !strings.Contains(result.text, "not approved") || len(calls) != 0 {
		t.Fatalf("denied action: %+v", result)
	}
	allowed, id := request()
	f.command(domainipc.PreviewCommand{Op: "provider.approval", Request: id})
	if result := <-allowed; result.err != nil || !strings.Contains(result.text, "accepted the launch") || len(calls) != 1 {
		t.Fatalf("approved action: %+v", result)
	}
	if call := <-calls; call.Name != "apps" || call.Node != "Media" || call.View.Session != wm.ID || call.View.Targets["Media"] != 31 {
		t.Fatalf("incorrectly scoped command: %+v", call)
	}
	f.rejected(domainipc.PreviewCommand{Op: "provider.approval", Request: id})

	stale, id := request()
	s.Disconnect(wm)
	s.Ready(s.Connect("second-session"), true)
	f.command(domainipc.PreviewCommand{Op: "provider.approval", Request: id})
	if result := <-stale; result.err == nil || !strings.Contains(result.err.Error(), "desktop context changed") || len(calls) != 0 {
		t.Fatalf("stale action: %+v", result)
	}

	stopped, id := request()
	f.command(domainipc.PreviewCommand{Op: "stop-home"})
	if _, err := s.CoordinatorPreviewCommand(domainipc.PreviewCommand{Op: "provider.approval", Request: id}); err == nil {
		t.Fatal("a stopped request could still be approved")
	}
	if result := <-stopped; result.err == nil || len(calls) != 0 {
		t.Fatalf("stopped action: %+v", result)
	}
	coordinatorWait(t, s, domainipc.PreviewQuery{}, func(v domainipc.PreviewView) bool { return !v.Busy })
}

func TestCodexHomeDesktopUpgradesExistingConversation(t *testing.T) {
	f, runtime, _, _ := newProviderGoalFixture(t)
	s := f.service
	f.command(domainipc.PreviewCommand{Op: "say", Key: "old", Text: "This is our existing conversation."})
	old := runtime.next(t)
	old.send(t, agentprovider.Event{Kind: agentprovider.Session, SessionID: "old-thread"})
	old.complete(t, "The visible reply stays.")
	coordinatorWait(t, s, domainipc.PreviewQuery{}, func(v domainipc.PreviewView) bool { return !v.Busy })

	s.UseCoordinatorDesktop(func(domainipc.ShellRun) error { return nil })
	f.command(domainipc.PreviewCommand{Op: "say", Key: "upgrade", Text: "What is open?"})
	upgraded := runtime.next(t)
	if upgraded.request.SessionID != "" || !strings.Contains(upgraded.request.Prompt, "The visible reply stays.") ||
		!slices.ContainsFunc(upgraded.request.Tools, func(tool agentprovider.Tool) bool { return tool.Name == "desktop_run" }) {
		t.Fatalf("expected a fresh desktop-enabled thread with a handoff: %+v", upgraded.request)
	}
	upgraded.send(t, agentprovider.Event{Kind: agentprovider.Session, SessionID: "desktop-thread"})
	upgraded.complete(t, "I checked the desktop.")
	coordinatorWait(t, s, domainipc.PreviewQuery{}, func(v domainipc.PreviewView) bool { return !v.Busy })

	f.command(domainipc.PreviewCommand{Op: "say", Key: "resume", Text: "Check again."})
	resumed := runtime.next(t)
	if resumed.request.SessionID != "desktop-thread" {
		t.Fatalf("Home did not resume its upgraded thread: %+v", resumed.request)
	}
	resumed.complete(t, "Checked.")
	coordinatorWait(t, s, domainipc.PreviewQuery{}, func(v domainipc.PreviewView) bool { return !v.Busy })
}
