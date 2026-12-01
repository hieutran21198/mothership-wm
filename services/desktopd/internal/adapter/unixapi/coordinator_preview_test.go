package unixapi

import (
	"context"
	"path/filepath"
	"testing"

	"mothership-wm/internal/domainipc"
	"mothership-wm/services/desktopd/internal/agentprovider"
	"mothership-wm/services/desktopd/internal/app"
)

func TestPreviewWireDisabled(t *testing.T) {
	s := newTestServer(t)
	if got := s.snapshot().CoordinatorRevision; got != nil {
		t.Fatalf("disabled snapshot has preview revision %d", *got)
	}
	s.refused(domainipc.CoordinatorPreviewGet, `{}`, "unavailable")
	s.refused(domainipc.CoordinatorPreviewCommand, `{"op":"interpret"}`, "unavailable")
}

func TestPreviewWire(t *testing.T) {
	p := fakeProcesses(t)
	service := app.New(nil, nil, nil)
	if err := service.UseCoordinatorPreview(filepath.Join(t.TempDir(), "preview.json")); err != nil {
		t.Fatal(err)
	}
	s := testServerWithService(t, "", service)
	s.ok(domainipc.CreateMethod, `{"domain":"Dev"}`)
	stream := s.request(1, domainipc.SubscribeMethod, `{}`)
	snapshot := decode[domainipc.Snapshot](t, success(t, stream, 1))
	if snapshot.CoordinatorRevision == nil || *snapshot.CoordinatorRevision != 0 {
		t.Fatalf("unexpected first snapshot: %+v", snapshot)
	}
	cmd := s.request(2, domainipc.CoordinatorPreviewCommand,
		`{"op":"interpret","key":"request-1","text":"Review the draft","node":"Dev"}`)
	receipt := decode[domainipc.PreviewReceipt](t, success(t, cmd, 2))
	change := receive[domainipc.Event](t, stream)
	if change.Event != domainipc.CoordinatorPreviewEvent || receipt.Revision != 1 {
		t.Fatalf("unexpected change %+v for %+v", change, receipt)
	}
	if err := snapshot.Apply(change); err != nil {
		t.Fatal(err)
	}
	if got := *snapshot.CoordinatorRevision; got != receipt.Revision {
		t.Fatalf("folded revision %d != receipt revision %d", got, receipt.Revision)
	}
	if stored := s.snapshot(); stored.CoordinatorRevision == nil || *stored.CoordinatorRevision != receipt.Revision {
		t.Fatalf("reconnect snapshot omitted preview revision: %+v", stored)
	}
	view := decode[domainipc.PreviewView](t, success(t, s.request(3, domainipc.CoordinatorPreviewGet, `{}`), 3))
	if view.Revision != receipt.Revision || len(view.Objectives) != 1 || view.Objectives[0].ID != receipt.Objective ||
		view.Objectives[0].Assignments[0].Target.Node != "Dev" || len(view.Events) != 0 {
		t.Fatalf("unexpected compact query: %+v", view)
	}
	s.agent(p, "Codex", "codex")
	p.as(tool)
	s.refused(domainipc.CoordinatorPreviewGet, `{}`, "forbidden")
	s.refused(domainipc.CoordinatorPreviewCommand, `{"op":"dispatch","objective":1}`, "forbidden")
}

type catalogFixture struct {
	agentprovider.Provider
}

func (catalogFixture) ModelCatalog(context.Context) ([]agentprovider.Model, error) {
	return []agentprovider.Model{{
		ID: "native", Label: "Native", Default: true, Efforts: []string{"medium", "high"}, DefaultEffort: "medium",
	}}, nil
}

func TestCoordinatorModelsWire(t *testing.T) {
	ctx, cancel := context.WithCancel(context.Background())
	defer cancel()
	service := app.New(nil, nil, nil)
	config := app.CoordinatorConfig{Providers: []app.CoordinatorProvider{
		{PreviewProvider: domainipc.PreviewProvider{ID: "codex", Available: true}, Runtime: catalogFixture{}},
	}}
	if err := service.UseCoordinatorProviders(ctx, filepath.Join(t.TempDir(), "journal.json"), config); err != nil {
		t.Fatal(err)
	}
	s := testServerWithService(t, "", service)
	call := s.request(1, domainipc.CoordinatorModelsGet, `{"provider":"codex"}`)
	got := decode[domainipc.PreviewModels](t, success(t, call, 1))
	if len(got.Models) != 1 || len(got.Models[0].Efforts) != 2 || got.Models[0].DefaultEffort != "medium" || !got.Models[0].Default {
		t.Fatalf("unexpected catalog: %+v", got)
	}
	if snapshot := s.snapshot(); snapshot.CoordinatorRevision == nil || *snapshot.CoordinatorRevision != 0 {
		t.Fatalf("reading models changed orchestration: %+v", snapshot.CoordinatorRevision)
	}
}
