package app

import (
	"errors"
	"os"
	"path/filepath"
	"testing"
	"time"

	"mothership-wm/internal/domainipc"
	"mothership-wm/services/desktopd/internal/domain"
)

type previewFixture struct {
	t       *testing.T
	service *Service
	journal string
	pending []func()
}

func newPreviewFixture(t *testing.T) *previewFixture {
	t.Helper()
	f := &previewFixture{
		t: t, journal: filepath.Join(t.TempDir(), "preview.json"),
		service: New([]domain.Node{{Name: "Dev", CreatedAt: 1}, {Name: "QA", CreatedAt: 2}}, nil, nil),
	}
	if err := f.service.UseCoordinatorPreview(f.journal); err != nil {
		t.Fatal(err)
	}
	f.service.coordinatorPreview.schedule = func(_ time.Duration, next func()) {
		f.pending = append(f.pending, next)
	}
	return f
}

func (f *previewFixture) command(c domainipc.PreviewCommand) domainipc.PreviewReceipt {
	f.t.Helper()
	r, err := f.service.CoordinatorPreviewCommand(c)
	if err != nil {
		f.t.Fatalf("%s: %v", c.Op, err)
	}
	return r
}

func (f *previewFixture) rejected(c domainipc.PreviewCommand) {
	f.t.Helper()
	before := f.service.Snapshot().Revision
	if _, err := f.service.CoordinatorPreviewCommand(c); err == nil {
		f.t.Fatalf("unexpected acceptance: %+v", c)
	}
	if f.service.Snapshot().Revision != before {
		f.t.Fatalf("rejected action published a revision: %+v", c)
	}
}

func (f *previewFixture) takeCallback() func() {
	f.t.Helper()
	if len(f.pending) == 0 {
		f.t.Fatal("mock callback queue is empty")
	}
	next := f.pending[0]
	f.pending = f.pending[1:]
	return next
}

func (f *previewFixture) drain() {
	for len(f.pending) != 0 {
		f.takeCallback()()
	}
}

func (f *previewFixture) view(id uint64, node string) domainipc.PreviewView {
	f.t.Helper()
	v, err := f.service.CoordinatorPreviewView(domainipc.PreviewQuery{Objective: id, Node: node})
	if err != nil {
		f.t.Fatal(err)
	}
	return v
}

func TestCoordinatorPreviewReplaysAndInterruptsPendingWork(t *testing.T) {
	f := newPreviewFixture(t)
	first := domainipc.PreviewCommand{Op: "interpret", Key: "dev", Text: "Draft the change summary", Node: "Dev"}
	dev := f.command(first)
	f.command(domainipc.PreviewCommand{Op: "dispatch", Objective: dev.Objective})
	f.drain()
	if a := f.view(dev.Objective, "Dev").Objective.Assignments[0]; a.Request == 0 || a.State != previewWaiting {
		t.Fatalf("expected pending approval, got %+v", a)
	}
	qa := f.command(domainipc.PreviewCommand{Op: "interpret", Key: "qa", Text: "Review the handoff", Node: "QA"})
	f.command(domainipc.PreviewCommand{Op: "dispatch", Objective: qa.Objective})
	before := f.view(0, "").Revision
	if repeat := f.command(first); repeat != dev || f.view(0, "").Revision != before {
		t.Fatalf("duplicate submission changed the saved receipt: %+v vs %+v", repeat, dev)
	}

	restored := New(f.service.Snapshot().Nodes, nil, nil)
	if err := restored.UseCoordinatorPreview(f.journal); err != nil {
		t.Fatal(err)
	}
	if r := restored.Snapshot().CoordinatorRevision; r == nil || *r != before+2 {
		t.Fatalf("unexpected checkpoint revision: %v", r)
	}
	f.service = restored
	for _, id := range []uint64{dev.Objective, qa.Objective} {
		v := f.view(id, "")
		a := v.Objective.Assignments[0]
		if a.State != "Interrupted" || a.Attempt != 1 || a.Request != 0 || v.Events[len(v.Events)-1].Kind != "interrupted" {
			t.Fatalf("restored objective %d incorrectly: %+v", id, v)
		}
	}
	if repeat := f.command(first); repeat != dev {
		t.Fatalf("receipt did not survive restart: %+v instead of %+v", repeat, dev)
	}
}

func TestCoordinatorPreviewScopesApprovalsAndKeepsOtherWorkRunning(t *testing.T) {
	f := newPreviewFixture(t)
	dev := f.command(domainipc.PreviewCommand{Op: "interpret", Key: "dev", Text: "Draft the change summary", Node: "Dev"}).Objective
	qa := f.command(domainipc.PreviewCommand{Op: "interpret", Key: "qa", Text: "Write the review notes", Node: "QA"}).Objective
	double := f.command(domainipc.PreviewCommand{Op: "interpret", Key: "compare", Text: "Compare the fixture results", Node: "Dev"}).Objective
	f.command(domainipc.PreviewCommand{Op: "dispatch", Objective: dev})
	f.command(domainipc.PreviewCommand{Op: "dispatch", Objective: qa})
	f.rejected(domainipc.PreviewCommand{Op: "dispatch", Objective: double})
	f.drain()
	devRequest := f.view(dev, "Dev").Objective.Assignments[0].Request
	qaRequest := f.view(qa, "QA").Objective.Assignments[0].Request
	if devRequest == 0 || qaRequest == 0 || devRequest == qaRequest {
		t.Fatalf("distinct requests expected: %d and %d", devRequest, qaRequest)
	}
	f.rejected(domainipc.PreviewCommand{Op: "approve", Objective: dev, Node: "Dev", Attempt: 1, Request: qaRequest})
	f.rejected(domainipc.PreviewCommand{Op: "approve", Objective: dev, Node: "QA", Attempt: 1, Request: devRequest})
	f.rejected(domainipc.PreviewCommand{Op: "approve", Objective: dev, Node: "Dev", Attempt: 2, Request: devRequest})
	f.command(domainipc.PreviewCommand{Op: "approve", Objective: dev, Node: "Dev", Attempt: 1, Request: devRequest})
	f.rejected(domainipc.PreviewCommand{Op: "approve", Objective: dev, Node: "Dev", Attempt: 1, Request: devRequest})
	f.command(domainipc.PreviewCommand{Op: "deny", Objective: qa, Node: "QA", Attempt: 1, Request: qaRequest})
	f.drain()
	if a := f.view(dev, "Dev").Objective.Assignments[0]; a.State != "Result returned" || a.Result == "" {
		t.Fatalf("unrelated denial interrupted the accepted assignment: %+v", a)
	}
	if a := f.view(qa, "QA").Objective.Assignments[0]; a.State != previewCancelled || a.Result != "" {
		t.Fatalf("denied simulation produced a result: %+v", a)
	}
	f.command(domainipc.PreviewCommand{Op: "complete", Objective: dev})
	if o := f.view(dev, "").Objective; o.State != previewCompleted {
		t.Fatalf("review did not settle: %+v", o)
	}

	f.command(domainipc.PreviewCommand{Op: "dispatch", Objective: double})
	f.drain()
	for _, node := range []string{"Dev", "QA"} {
		v := f.view(double, node)
		if len(v.Objective.Assignments) != 1 || v.Objective.State != previewReview ||
			v.Objective.Assignments[0].State != "Result returned" || v.Objective.Assignments[0].Target.Node != node {
			t.Fatalf("parallel results were not independently reviewable for %s: %+v", node, v)
		}
	}
}

func TestCoordinatorPreviewFencesCallbacksAcrossCancellationAndRetry(t *testing.T) {
	f := newPreviewFixture(t)
	id := f.command(domainipc.PreviewCommand{Op: "interpret", Key: "handoff", Text: "Review the handoff", Node: "Dev"}).Objective
	f.command(domainipc.PreviewCommand{Op: "dispatch", Objective: id})
	f.takeCallback()()
	firstOutput := f.takeCallback()
	firstOutput()
	revision := f.view(0, "").Revision
	firstOutput()
	if f.view(0, "").Revision != revision || len(f.pending) != 1 {
		t.Fatal("duplicate callback advanced the current attempt")
	}
	f.drain()
	if a := f.view(id, "Dev").Objective.Assignments[0]; a.State != "Failed" || a.Attempt != 1 {
		t.Fatalf("first run did not reproduce the fixture failure: %+v", a)
	}
	f.command(domainipc.PreviewCommand{Op: "retry", Objective: id, Node: "Dev", Attempt: 1})
	staleStart := f.takeCallback()
	f.command(domainipc.PreviewCommand{Op: "cancel", Objective: id, Node: "Dev", Attempt: 2})
	f.command(domainipc.PreviewCommand{Op: "retry", Objective: id, Node: "Dev", Attempt: 2})
	revision = f.view(0, "").Revision
	staleStart()
	if v := f.view(id, "Dev"); v.Revision != revision || v.Objective.Assignments[0].State != "Queued" {
		t.Fatalf("stale callback escaped its attempt: %+v", v)
	}
	f.drain()
	if a := f.view(id, "Dev").Objective.Assignments[0]; a.State != "Result returned" || a.Attempt != 3 || a.Result == "" {
		t.Fatalf("retry did not produce evidence: %+v", a)
	}
}

func TestCoordinatorPreviewRejectsInvalidJournalAtStartup(t *testing.T) {
	invalid := filepath.Join(t.TempDir(), "preview.json")
	if err := os.WriteFile(invalid, []byte(`[{"sequence":2}]`), 0600); err != nil {
		t.Fatal(err)
	}
	for _, path := range []string{"preview.json", invalid, filepath.Join(t.TempDir(), "missing", "preview.json")} {
		s := New(nil, nil, nil)
		if err := s.UseCoordinatorPreview(path); err == nil {
			t.Fatalf("started preview with invalid journal %q", path)
		}
		if _, err := s.CoordinatorPreviewView(domainipc.PreviewQuery{}); !errors.Is(err, ErrCoordinatorPreviewDisabled) {
			t.Fatalf("expected disabled preview, got %v", err)
		}
	}
}
