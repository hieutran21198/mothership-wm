package main

import (
	"os"
	"path/filepath"
	"strings"
	"testing"
)

func writeDocs(t *testing.T, files map[string]string) string {
	t.Helper()
	root := t.TempDir()
	for name, body := range files {
		p := filepath.Join(root, "docs", "software-knowledges", name)
		if err := os.MkdirAll(filepath.Dir(p), 0o755); err != nil {
			t.Fatal(err)
		}
		if err := os.WriteFile(p, []byte(body), 0o644); err != nil {
			t.Fatal(err)
		}
	}
	return root
}

const goalDoc = `# Work in Nodes

The desktop user keeps one piece of work in each Node.

## Success criteria

| ID | Criterion | Proven by |
| --- | --- | --- |
| G-NODE-SILENT-1 | **Hold.** No toast appears. | [F-SILENT-1](../flows/run-silent.md#f-silent-1) |
| G-NODE-SILENT-2 | Audio is muted. | [Audio](../flows/run-silent.md#audio) |
| G-NODE-SILENT-3 | A digest shows. | [F-SILENT-9](../flows/run-silent.md#f-silent-9) |
| G-NODE-LOAD-1 | Save apps. | [F-LOAD-1](../flows/launch.md#f-load-1), [F-LOAD-2 through F-LOAD-3](../flows/launch.md#scenarios) |

## Flows

- [Run silent](../flows/run-silent.md).

## Work in a Node without interruptions

Need text.

## Carry a Node's working context

**Proposed** 2026-12-02, not approved.
`

const silentFlow = `# Run silent in a Node

**Status:** implemented 2026-11-27 (first draft reviewed); owner accepted in a native session.
Supports [Work in a Node](../goals/work-in-nodes.md#work-in-a-node-without-interruptions).

## Audio

Text.

## Scenarios

### F-SILENT-1

Send a notice. No toast appears. Covers G-NODE-SILENT-1.

### F-SILENT-2

Nobody cites this. Covers G-NODE-SILENT-2 and G-NODE-GONE-1.
`

const launchFlow = `# Launch a loadout

**Status:** proposed 2026-12-02, not approved.
Supports [Carry](../goals/work-in-nodes.md#carry-a-nodes-working-context).

## Scenarios

| Scenario | Given | When | Then | Covers |
| --- | --- | --- | --- | --- |
| <a id="f-load-1"></a>F-LOAD-1 Save | A Node | Save | Saved | G-NODE-LOAD-1 |
| F-LOAD-2 | A | B | C | G-NODE-LOAD-1 |
| F-LOAD-3 | A | B | C | G-NODE-LOAD-1, G-NODE-NEW-1 |

## Verification

| F-LOAD-1 | Passed. |
`

func TestLoadResolvesProofsAndReportsIssues(t *testing.T) {
	root := writeDocs(t, map[string]string{
		"goals/work-in-nodes.md": goalDoc,
		"flows/run-silent.md":    silentFlow,
		"flows/launch.md":        launchFlow,
		"flows/README.md":        "# Flows\n\n| Goal | Flows |\n| --- | --- |\n| [Work in Nodes](../goals/work-in-nodes.md) | [Run silent](run-silent.md) |\n",
	})
	m, err := Load(root)
	if err != nil {
		t.Fatal(err)
	}
	g := m.Goals[0]
	if g.Prefix != "NODE" || len(g.Criteria) != 4 || g.Parts[1].State != "proposed" {
		t.Fatalf("goal parsed as %+v", g)
	}
	if c := g.Criteria[0]; c.Label != "Hold" || c.Text != "No toast appears." || c.Proofs[0].Scenario != "F-SILENT-1" {
		t.Fatalf("criterion parsed as %+v", c)
	}
	if p := g.Criteria[1].Proofs[0]; !p.OK || p.Scenario != "" {
		t.Fatalf("a section proof should resolve without a scenario: %+v", p)
	}
	if n := len(g.Criteria[3].Proofs); n != 3 {
		t.Fatalf("range should expand to 3 proofs, got %d", n)
	}
	flows := map[string]*Flow{}
	for _, f := range m.Flows {
		flows[f.ID] = f
	}
	if s := flows["run-silent"].Status; s != "done" {
		t.Fatalf("run-silent status = %s; a parenthetical draft must not count", s)
	}
	if s := flows["launch"].Status; s != "proposed" {
		t.Fatalf("launch status = %s", s)
	}
	if n := len(flows["launch"].Scenarios); n != 3 {
		t.Fatalf("launch should keep 3 scenarios, not the verification row; got %d", n)
	}
	want := []string{
		"error missing scenario G-NODE-SILENT-3",
		"error stale criterion G-NODE-GONE-1",
		"warn one-way link F-SILENT-2 covers G-NODE-SILENT-2",
		"warn unowned flow",
		"info proposed criterion G-NODE-NEW-1",
	}
	var got []string
	for _, is := range m.Issues {
		got = append(got, is.Level+" "+is.Kind+" "+is.Message)
	}
	all := strings.Join(got, "\n")
	for _, w := range want {
		parts := strings.Fields(w)
		found := false
		for _, line := range got {
			ok := true
			for _, p := range parts {
				if !strings.Contains(line, p) {
					ok = false
				}
			}
			found = found || ok
		}
		if !found {
			t.Errorf("missing issue %q in:\n%s", w, all)
		}
	}
	if m.Stats.Errors != 2 {
		t.Errorf("errors = %d, want 2:\n%s", m.Stats.Errors, all)
	}
}

func TestWriteEmbedsData(t *testing.T) {
	m := &Map{Goals: []*Goal{{ID: "g", Title: "A </script> title"}}}
	out := filepath.Join(t.TempDir(), "map.html")
	if err := write(m, out); err != nil {
		t.Fatal(err)
	}
	b, _ := os.ReadFile(out)
	if strings.Contains(string(b), "/*DATA*/null") || strings.Count(string(b), "</script>") != 1 {
		t.Fatal("data block was not embedded safely")
	}
}

// The repository's own knowledge must have no errors.
func TestRepositoryKnowledge(t *testing.T) {
	m, err := Load(filepath.Join("..", ".."))
	if err != nil {
		t.Fatal(err)
	}
	for _, is := range m.Issues {
		if is.Level == "error" {
			t.Errorf("%s:%d %s", is.File, is.Line, is.Message)
		}
	}
}
