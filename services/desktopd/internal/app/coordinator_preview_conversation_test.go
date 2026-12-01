package app

import (
	"encoding/json"
	"path/filepath"
	"strings"
	"testing"

	"mothership-wm/internal/domainipc"
	"mothership-wm/services/desktopd/internal/domain"
)

func (f *previewFixture) say(key, text string) domainipc.PreviewReceipt {
	f.t.Helper()
	return f.command(domainipc.PreviewCommand{Op: "say", Key: key, Text: text})
}

func (f *previewFixture) conversation(before uint64) domainipc.PreviewView {
	f.t.Helper()
	v, err := f.service.CoordinatorPreviewView(domainipc.PreviewQuery{Conversation: true, Before: before})
	if err != nil {
		f.t.Fatal(err)
	}
	return v
}

func TestCoordinatorConversationPersistsWithoutMakingWork(t *testing.T) {
	f := newPreviewFixture(t)
	first := f.say("priority", "What should we prioritize for the release?")
	if first.Objective != 0 || len(f.pending) != 0 || len(f.view(0, "").Objectives) != 0 {
		t.Fatal("a personal question created work")
	}
	if again := f.say("priority", "Some other text"); again != first || f.conversation(0).Revision != first.Revision {
		t.Fatal("one message key produced multiple replies")
	}
	if messages := f.conversation(0).Messages; len(messages) != 2 || messages[0].Role != "operator" || messages[1].Role != "coordinator" {
		t.Fatalf("operator and coordinator weren't both projected: %+v", messages)
	}
	restored := New(f.service.Snapshot().Nodes, nil, nil)
	if err := restored.UseCoordinatorPreview(f.journal); err != nil {
		t.Fatal(err)
	}
	f.service = restored
	f.say("follow-up", "What did we decide?")
	messages := f.conversation(0).Messages
	if len(messages) != 4 || !strings.Contains(messages[3].Text, "who owns the handoff") {
		t.Fatalf("follow-up did not use the restored conversation: %+v", messages)
	}
}

func TestCoordinatorConversationDispatchesAndReturnsNamedResults(t *testing.T) {
	f := newPreviewFixture(t)
	for _, name := range []string{"Docs", "Research", "Ops"} {
		if err := f.service.CreateNode(name, ""); err != nil {
			t.Fatal(err)
		}
	}
	compare := f.say("compare", "Compare the release notes across Docs and Research")
	if compare.Objective == 0 || len(f.pending) != 2 {
		t.Fatal("explicit comparison did not dispatch two assignments")
	}
	if again := f.say("compare", "Compare the release notes across Docs and Research"); again != compare || len(f.pending) != 2 {
		t.Fatal("a repeated message dispatched again")
	}
	handoff := f.say("handoff", "Check the handoff in Ops")
	f.say("status", "What is the status in Ops?")
	f.drain()
	if o := f.view(compare.Objective, "").Objective; o.State != previewCompleted ||
		len(o.Assignments) != 2 || o.Assignments[0].Target.Node != "Docs" || o.Assignments[1].Target.Node != "Research" {
		t.Fatalf("unexpected completed comparison: %+v", o)
	}
	if a := f.view(handoff.Objective, "Ops").Objective.Assignments[0]; a.State != "Failed" || a.Attempt != 1 {
		t.Fatalf("Ops did not exercise its failure: %+v", a)
	}
	results, followups := 0, 0
	for _, m := range f.conversation(0).Messages {
		if m.Kind == "result" && m.Objective == compare.Objective && m.Role == "coordinator" {
			results++
			if strings.Contains(m.Text, "Both ships flagged") {
				followups++
			}
		}
	}
	if results != 2 || followups != 1 {
		t.Fatalf("wanted two Home results and one combined follow-up, got %d and %d", results, followups)
	}
	f.say("retry", "Retry Ops")
	f.drain()
	if o := f.view(handoff.Objective, "Ops").Objective; o.State != previewCompleted || o.Assignments[0].Attempt != 2 {
		t.Fatalf("scoped retry did not settle: %+v", o)
	}
}

func TestCoordinatorConversationCreatesOneNodeEvenAfterJournalFailure(t *testing.T) {
	f := newPreviewFixture(t)
	var saved []domain.Node
	f.service.saveNode = func(n domain.Node) error {
		saved = append(saved, n)
		return nil
	}
	text := "Open a new ship for the migration and outline the handoff"
	f.service.coordinatorPreview.path = filepath.Join(t.TempDir(), "missing", "journal.json")
	if _, err := f.service.CoordinatorPreviewCommand(domainipc.PreviewCommand{Op: "say", Key: "migration", Text: text}); err == nil {
		t.Fatal("invalid journal location did not fail")
	}
	f.service.coordinatorPreview.path = f.journal
	migration := f.say("migration", text)
	if migration.Objective == 0 || len(saved) != 1 || saved[0].Name != "Migration" || saved[0].Shortcut == 0 {
		t.Fatalf("node creation did not use the normal owner or retried it: %+v", saved)
	}
	f.drain()
	if o := f.view(migration.Objective, "Migration").Objective; o.State != previewCompleted || o.Assignments[0].Result == "" {
		t.Fatalf("new Node has no handoff result: %+v", o)
	}
}

func TestCoordinatorScopedGuidanceAndRedirectDoNotRestartOtherWork(t *testing.T) {
	f := newPreviewFixture(t)
	if err := f.service.CreateNode("Docs", ""); err != nil {
		t.Fatal(err)
	}
	dev := f.say("handoff", "Check the handoff in Dev").Objective
	f.say("unrelated", "Stop the afternoon meeting")
	if a := f.view(dev, "Dev").Objective.Assignments[0]; a.State != "Queued" {
		t.Fatalf("an unrelated stop command changed the active attempt: %+v", a)
	}
	qa := f.say("draft", "Review the draft in QA").Objective
	oldCallback := f.takeCallback()
	f.say("redirect", "Redirect Dev to Docs")
	oldCallback()
	if a := f.view(dev, "Docs").Objective.Assignments[0]; a.Attempt != 2 || a.State != "Queued" {
		t.Fatalf("old callback escaped redirected attempt: %+v", a)
	}
	f.drain()
	req := f.view(qa, "QA").Objective.Assignments[0].Request
	f.command(domainipc.PreviewCommand{Op: "steer", Objective: qa, Node: "QA", Attempt: 1, Text: "Check the validation criteria"})
	if a := f.view(qa, "QA").Objective.Assignments[0]; a.State != previewWaiting || a.Request != req {
		t.Fatalf("guidance changed the open approval: %+v", a)
	}
	f.command(domainipc.PreviewCommand{Op: "approve", Objective: qa, Node: "QA", Attempt: 1, Request: req})
	f.drain()
	if a := f.view(qa, "QA").Objective.Assignments[0]; a.Attempt != 1 || !strings.Contains(a.Result, "Check the validation criteria") {
		t.Fatalf("guidance did not stay in its original attempt: %+v", a)
	}
	if a := f.view(dev, "Docs").Objective.Assignments[0]; a.Attempt != 2 || a.Result == "" {
		t.Fatalf("guidance in QA altered the redirected assignment: %+v", a)
	}
}

func TestCoordinatorConversationPagesAtEventBoundaries(t *testing.T) {
	f := newPreviewFixture(t)
	for key := 'a'; key <= 'p'; key++ {
		f.say(string(key), strings.Repeat("<", 200))
	}
	newest := f.conversation(0)
	older := f.conversation(newest.Messages[0].Sequence)
	if !newest.HasEarlier || older.HasEarlier || len(newest.Messages)+len(older.Messages) != 32 {
		t.Fatalf("unexpected page split: %d + %d", len(newest.Messages), len(older.Messages))
	}
	if last := older.Messages[len(older.Messages)-1]; last.Sequence >= newest.Messages[0].Sequence || last.Role != "coordinator" {
		t.Fatalf("page cut through an exchange: %+v", last)
	}
	for _, page := range []domainipc.PreviewView{newest, older} {
		encoded, err := json.Marshal(page)
		if err != nil || len(encoded) >= domainipc.MaxPacket-512 {
			t.Fatalf("oversized encoded page: %d bytes, %v", len(encoded), err)
		}
	}
}
