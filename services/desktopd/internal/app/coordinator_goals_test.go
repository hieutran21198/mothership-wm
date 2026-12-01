package app

import (
	"encoding/json"
	"os"
	"path/filepath"
	"strings"
	"testing"

	"mothership-wm/internal/domainipc"
)

func (f *previewFixture) goal(id uint64) domainipc.PreviewView {
	f.t.Helper()
	v, err := f.service.CoordinatorPreviewView(domainipc.PreviewQuery{Goal: id})
	if err != nil || v.Goal == nil {
		f.t.Fatalf("goal query: %v", err)
	}
	return v
}

func TestMockGoalHandoffsAndVersionedReview(t *testing.T) {
	for _, mode := range []string{"review", "automatic"} {
		t.Run(mode, func(t *testing.T) {
			f := newPreviewFixture(t)
			for _, name := range []string{"Docs", "Ops"} {
				if err := f.service.CreateNode(name, ""); err != nil {
					t.Fatal(err)
				}
			}
			op := domainipc.PreviewCommand{Op: "say", Key: "announce", Completion: mode, Text: "Draft the release announcement"}
			root := f.command(op).Objective
			f.drain()
			v := f.goal(root)
			if v.Goal.State != goalInput || len(v.Objectives) != 3 || !strings.Contains(v.Goal.Evidence, "calendar") {
				t.Fatalf("missing checks before asking: %+v", v)
			}
			answer := domainipc.PreviewCommand{Op: "goal.answer", Objective: root, Request: v.Goal.Revision, Text: "December 12"}
			first := f.command(answer)
			if again := f.command(answer); again != first {
				t.Fatal("duplicate answer caused another assignment")
			}
			f.drain()
			v = f.goal(root)
			if !strings.Contains(v.Goal.Evidence, "December 12") || len(v.Objectives) != 5 {
				t.Fatalf("missing checked revision: %+v", v)
			}
			if mode == "automatic" {
				if v.Goal.State != previewCompleted {
					t.Fatal(v.Goal)
				}
				return
			}
			if v.Goal.State != goalReview {
				t.Fatal(v.Goal)
			}
			accept := domainipc.PreviewCommand{Op: "goal.accept", Objective: root, Request: v.Goal.Revision}
			revision := domainipc.PreviewCommand{Op: "goal.revise", Objective: root, Request: v.Goal.Revision, Text: "Include the maintenance window"}
			f.command(revision)
			f.rejected(accept)
			f.drain()
			v = f.goal(root)
			if len(v.Objectives) != 7 || !strings.Contains(v.Goal.Evidence, "maintenance window") {
				t.Fatalf("revision was not checked: %+v", v)
			}
			f.rejected(accept)
			accept.Request = v.Goal.Revision
			first = f.command(accept)
			if again := f.command(accept); again != first {
				t.Fatal("duplicate acceptance changed the goal")
			}
			restored := New(f.service.Snapshot().Nodes, nil, nil)
			if err := restored.UseCoordinatorPreview(f.journal); err != nil {
				t.Fatal(err)
			}
			f.service = restored
			if v = f.goal(root); v.Goal.State != previewCompleted || v.Goal.Revision != first.Revision {
				t.Fatal(v.Goal)
			}
		})
	}
}

func TestGoalPagingPreservesEveryWaitingItem(t *testing.T) {
	p := coordinatorPreview{}
	for i := uint64(1); i < 190; i++ {
		p.goals = append(p.goals, domainipc.PreviewGoal{ID: i, State: goalInput, Text: strings.Repeat("<", 120), Evidence: strings.Repeat("?", 800)})
	}
	seen := map[uint64]bool{}
	cursor := uint64(0)
	for {
		v := domainipc.PreviewView{}
		p.appendGoalPage(&v, cursor)
		body, err := json.Marshal(v)
		if err != nil || len(body) >= domainipc.MaxPacket {
			t.Fatalf("invalid packet size %d", len(body))
		}
		for _, g := range v.Goals {
			if seen[g.ID] {
				t.Fatalf("repeated goal %d", g.ID)
			}
			seen[g.ID] = true
		}
		if v.NextGoal == 0 {
			break
		}
		if v.NextGoal == cursor || len(v.Goals) == 0 {
			t.Fatal("page cursor stalled")
		}
		cursor = v.NextGoal
	}
	if len(seen) != len(p.goals) {
		t.Fatalf("missing %d goals", len(p.goals)-len(seen))
	}
}

func TestCaptureGoalArtifactsFreezesReturnedFiles(t *testing.T) {
	root := t.TempDir()
	outside := t.TempDir()
	if err := os.WriteFile(filepath.Join(root, "report.md"), []byte("Checked first revision"), 0600); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(filepath.Join(outside, "hidden"), []byte("outside"), 0600); err != nil {
		t.Fatal(err)
	}
	if err := os.Symlink(outside, filepath.Join(root, "external")); err != nil {
		t.Fatal(err)
	}
	result := "Summary\nArtifact: report.md\nArtifact: report.md\nArtifact: external/hidden\nArtifact: missing.md"
	files := captureProviderArtifacts(root, result)
	if len(files) != 3 || len(files[0].Digest) != 64 || files[1].Digest != "" || files[2].Digest != "" {
		t.Fatalf("bad evidence: %+v", files)
	}
	if err := os.WriteFile(filepath.Join(root, "report.md"), []byte("Changed"), 0600); err != nil {
		t.Fatal(err)
	}
	if files[0].Excerpt != "Checked first revision" {
		t.Fatal("result does not preserve the returned revision")
	}
}

func TestInspectOnlyRecordedArtifactVersion(t *testing.T) {
	f, _, config, _ := newProviderGoalFixture(t)
	p := f.service.coordinatorPreview
	node := "Docs"
	workspace := config.Ships[node].Workspace
	if err := os.WriteFile(filepath.Join(workspace, "note.md"), []byte("First report"), 0600); err != nil {
		t.Fatal(err)
	}
	files := captureProviderArtifacts(workspace, "Artifact: note.md")
	f.service.mu.Lock()
	r, err := f.service.commitPreviewEvents(
		domainipc.PreviewEvent{Kind: "interpreted", Provider: "codex", Workspace: workspace, Text: "First task", Targets: []domainipc.PreviewTarget{f.service.previewNamedTarget(node)}},
		domainipc.PreviewEvent{Kind: "dispatched", Provider: "codex", Node: node},
		domainipc.PreviewEvent{Kind: "result", Provider: "codex", Node: node, Attempt: 1, Text: "First report", Artifacts: files},
		domainipc.PreviewEvent{Kind: "retried", Provider: "codex", Node: node, Attempt: 2},
	)
	f.service.mu.Unlock()
	if err != nil {
		t.Fatal(err)
	}
	q := domainipc.PreviewArtifactQuery{Objective: r.Objective, Node: node, Attempt: 1, Path: "note.md", Digest: files[0].Digest}
	loc, err := f.service.CoordinatorArtifact(q)
	if err != nil || loc.Workspace != workspace || loc.Digest != files[0].Digest {
		t.Fatalf("recorded version unavailable: %+v %v", loc, err)
	}
	view, err := f.service.CoordinatorPreviewView(domainipc.PreviewQuery{Objective: r.Objective, Node: node, Attempt: 1})
	if err != nil {
		t.Fatal(err)
	}
	found := false
	for _, e := range view.Events {
		if e.Kind == "result" && len(e.Artifacts) == 1 && e.Artifacts[0].Excerpt == "First report" {
			found = true
		}
	}
	if !found {
		t.Fatal("previous attempt's captured evidence omitted")
	}
	q.Attempt = 2
	if _, err := f.service.CoordinatorArtifact(q); err == nil {
		t.Fatal("accepted an unreported attempt")
	}
	q.Attempt = 1
	q.Digest = strings.Repeat("0", 64)
	if _, err := f.service.CoordinatorArtifact(q); err == nil {
		t.Fatal("accepted an unreported digest")
	}
	f.service.mu.Lock()
	p.native.config.Ships[node] = CoordinatorShip{Workspace: t.TempDir()}
	f.service.mu.Unlock()
	q.Digest = files[0].Digest
	if _, err := f.service.CoordinatorArtifact(q); err == nil {
		t.Fatal("followed a changed workspace binding")
	}
}
