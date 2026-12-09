package main

import (
	"fmt"
	"os"
	"path/filepath"
	"regexp"
	"sort"
	"strings"
)

// Map is the parsed Goal and Flow knowledge plus the issues found in it.
type Map struct {
	Goals  []*Goal `json:"goals"`
	Flows  []*Flow `json:"flows"`
	Issues []Issue `json:"issues"`
	Stats  Stats   `json:"stats"`
}

type Goal struct {
	ID       string       `json:"id"`
	Title    string       `json:"title"`
	Prefix   string       `json:"prefix"`
	Intro    string       `json:"intro"`
	Parts    []Part       `json:"parts"`
	Criteria []*Criterion `json:"criteria"`
}

type Part struct {
	Title  string `json:"title"`
	Anchor string `json:"anchor"`
	State  string `json:"state,omitempty"`
}

type Criterion struct {
	ID     string  `json:"id"`
	Part   string  `json:"part"`
	Label  string  `json:"label,omitempty"`
	Text   string  `json:"text"`
	Proofs []Proof `json:"proofs"`
	Line   int     `json:"line"`
}

// Proof is one "Proven by" link. Scenario is empty when it points at a Flow section.
type Proof struct {
	Flow     string `json:"flow"`
	Anchor   string `json:"anchor,omitempty"`
	Label    string `json:"label"`
	Scenario string `json:"scenario,omitempty"`
	OK       bool   `json:"ok"`
}

type Flow struct {
	ID         string      `json:"id"`
	Title      string      `json:"title"`
	Owner      string      `json:"owner,omitempty"`
	Status     string      `json:"status"`
	StatusText string      `json:"statusText,omitempty"`
	Scenarios  []*Scenario `json:"scenarios"`
	Goal       string      `json:"goal,omitempty"`
	Part       string      `json:"part,omitempty"`
	goalLine   int
	anchors    map[string]bool
}

type Scenario struct {
	ID      string   `json:"id"`
	Anchor  string   `json:"anchor,omitempty"`
	Title   string   `json:"title,omitempty"`
	Text    string   `json:"text"`
	Covers  []string `json:"covers,omitempty"`
	CitedBy []string `json:"citedBy,omitempty"`
	Line    int      `json:"line"`
}

type Issue struct {
	Level   string `json:"level"` // error, warn, info
	Kind    string `json:"kind"`
	File    string `json:"file"`
	Line    int    `json:"line,omitempty"`
	Message string `json:"message"`
}

type Stats struct {
	Goals, Criteria, Flows, Scenarios, CitedScenarios, Errors, Warnings int
}

var (
	reHeading   = regexp.MustCompile(`^(#{1,6})\s+(.+?)\s*$`)
	reGoalID    = regexp.MustCompile(`\bG-[A-Z][A-Z0-9]*(?:-[A-Z][A-Z0-9]*)*-\d+\b`)
	reCriterion = regexp.MustCompile(`^\|\s*(G-([A-Z][A-Z0-9]*)-([A-Z][A-Z0-9]*)-\d+)\s*\|(.*)\|\s*$`)
	reLink      = regexp.MustCompile(`\[([^\]]+)\]\(([^)\s]+)\)`)
	reScenHead  = regexp.MustCompile(`^(#{2,6})\s+(F-[A-Z][A-Z0-9-]*-\d+)\b\s*(.*)$`)
	reScenRow   = regexp.MustCompile(`^\|\s*(?:<a id="([^"]+)"></a>)?\s*(F-[A-Z][A-Z0-9-]*-\d+)\b([^|]*)\|(.*)\|\s*$`)
	reAnchorID  = regexp.MustCompile(`id="([^"]+)"`)
	reScenID    = regexp.MustCompile(`^F-[A-Z][A-Z0-9-]*-\d+$`)
	reBold      = regexp.MustCompile(`\*\*([^*]+)\*\*`)
	reCode      = regexp.MustCompile("`([^`]+)`")
	reGoalLink  = regexp.MustCompile(`(?:^|/)goals/([a-z0-9-]+)\.md(?:#([\w-]+))?$`)
	reParens    = regexp.MustCompile(`\([^()]*\)`)
)

// Slug follows the GitHub heading anchor rules the docs already link with.
func Slug(title string) string {
	s := strings.ToLower(strings.TrimSpace(plain(title)))
	var b strings.Builder
	for _, r := range s {
		switch {
		case r == ' ':
			b.WriteRune('-')
		case r == '-' || r == '_' || r >= '0' && r <= '9' || r >= 'a' && r <= 'z' || r > 127:
			b.WriteRune(r)
		}
	}
	return b.String()
}

// plain drops Markdown links, emphasis and code marks for display text.
func plain(s string) string {
	s = reLink.ReplaceAllString(s, "$1")
	s = reBold.ReplaceAllString(s, "$1")
	s = reCode.ReplaceAllString(s, "$1")
	s = regexp.MustCompile(`<[^>]+>`).ReplaceAllString(s, "")
	return strings.TrimSpace(s)
}

func cells(row string) []string {
	row = strings.TrimSpace(row)
	row = strings.TrimPrefix(row, "|")
	row = strings.TrimSuffix(row, "|")
	parts := strings.Split(row, "|")
	for i := range parts {
		parts[i] = strings.TrimSpace(parts[i])
	}
	return parts
}

func readLines(path string) ([]string, error) {
	b, err := os.ReadFile(path)
	if err != nil {
		return nil, err
	}
	return strings.Split(strings.TrimRight(string(b), "\n"), "\n"), nil
}

func mdFiles(dir string) ([]string, error) {
	entries, err := os.ReadDir(dir)
	if err != nil {
		return nil, err
	}
	var out []string
	for _, e := range entries {
		if !e.IsDir() && strings.HasSuffix(e.Name(), ".md") && e.Name() != "README.md" {
			out = append(out, e.Name())
		}
	}
	sort.Strings(out)
	return out, nil
}

// Load reads docs/software-knowledges under root and analyzes it.
func Load(root string) (*Map, error) {
	base := filepath.Join(root, "docs", "software-knowledges")
	m := &Map{}
	flowFiles, err := mdFiles(filepath.Join(base, "flows"))
	if err != nil {
		return nil, err
	}
	for _, name := range flowFiles {
		f, err := parseFlow(filepath.Join(base, "flows", name))
		if err != nil {
			return nil, err
		}
		m.Flows = append(m.Flows, f)
	}
	goalFiles, err := mdFiles(filepath.Join(base, "goals"))
	if err != nil {
		return nil, err
	}
	for _, name := range goalFiles {
		g, err := parseGoal(filepath.Join(base, "goals", name))
		if err != nil {
			return nil, err
		}
		m.Goals = append(m.Goals, g)
	}
	if lines, err := readLines(filepath.Join(base, "goals", "README.md")); err == nil {
		order := map[string]int{}
		for _, line := range lines {
			for _, l := range reLink.FindAllStringSubmatch(line, -1) {
				id := strings.TrimSuffix(l[2], ".md")
				if _, ok := order[id]; !ok && !strings.ContainsAny(id, "/#") {
					order[id] = len(order)
				}
			}
		}
		sort.SliceStable(m.Goals, func(i, j int) bool {
			oi, iok := order[m.Goals[i].ID]
			oj, jok := order[m.Goals[j].ID]
			return iok && (!jok || oi < oj)
		})
	}
	if err := readOwners(filepath.Join(base, "flows", "README.md"), m); err != nil {
		return nil, err
	}
	m.analyze()
	return m, nil
}

func parseGoal(path string) (*Goal, error) {
	lines, err := readLines(path)
	if err != nil {
		return nil, err
	}
	g := &Goal{ID: strings.TrimSuffix(filepath.Base(path), ".md")}
	section := ""
	var intro []string
	for i, line := range lines {
		if h := reHeading.FindStringSubmatch(line); h != nil {
			switch len(h[1]) {
			case 1:
				g.Title = plain(h[2])
			case 2:
				section = plain(h[2])
				if section != "Success criteria" && section != "Flows" {
					g.Parts = append(g.Parts, Part{Title: section, Anchor: Slug(h[2])})
				}
			}
			continue
		}
		if section == "" && strings.TrimSpace(line) != "" {
			intro = append(intro, strings.TrimSpace(line))
		}
		if len(g.Parts) > 0 && section == g.Parts[len(g.Parts)-1].Title && g.Parts[len(g.Parts)-1].State == "" {
			t := strings.TrimSpace(line)
			for _, s := range []string{"Proposed", "Draft", "Parked"} {
				if strings.HasPrefix(t, "**"+s) {
					g.Parts[len(g.Parts)-1].State = strings.ToLower(s)
				}
			}
		}
		c := reCriterion.FindStringSubmatch(line)
		if c == nil || section != "Success criteria" {
			continue
		}
		if g.Prefix == "" {
			g.Prefix = c[2]
		}
		cs := cells(line)
		crit := &Criterion{ID: c[1], Part: c[3], Line: i + 1}
		if len(cs) > 1 {
			text := cs[1]
			if b := regexp.MustCompile(`^\*\*([^*]+?)\.?\*\*\s*`).FindStringSubmatch(text); b != nil {
				crit.Label = b[1]
				text = text[len(b[0]):]
			}
			crit.Text = plain(text)
		}
		if len(cs) > 2 {
			for _, l := range reLink.FindAllStringSubmatch(cs[2], -1) {
				target := l[2]
				anchor := ""
				if j := strings.Index(target, "#"); j >= 0 {
					target, anchor = target[:j], target[j+1:]
				}
				crit.Proofs = append(crit.Proofs, Proof{
					Flow:   strings.TrimSuffix(filepath.Base(target), ".md"),
					Anchor: anchor,
					Label:  plain(l[1]),
				})
			}
		}
		g.Criteria = append(g.Criteria, crit)
	}
	g.Intro = plain(strings.Join(intro, " "))
	return g, nil
}

func parseFlow(path string) (*Flow, error) {
	lines, err := readLines(path)
	if err != nil {
		return nil, err
	}
	f := &Flow{ID: strings.TrimSuffix(filepath.Base(path), ".md"), anchors: map[string]bool{}}
	seen := map[string]bool{}
	var cur *Scenario
	curLevel := 0
	var block []string
	flush := func() {
		if cur == nil {
			return
		}
		body := strings.Join(block, " ")
		cur.Covers = uniq(reGoalID.FindAllString(body, -1))
		if cur.Text == "" {
			cur.Text = clip(plain(body), 320)
		}
		cur, block = nil, nil
	}
	for i, line := range lines {
		for _, id := range reAnchorID.FindAllStringSubmatch(line, -1) {
			f.anchors[id[1]] = true
		}
		if h := reHeading.FindStringSubmatch(line); h != nil {
			level := len(h[1])
			if level == 1 && f.Title == "" {
				f.Title = plain(h[2])
			}
			f.anchors[Slug(h[2])] = true
			if cur != nil && curLevel > 0 && level <= curLevel {
				flush()
			}
			if s := reScenHead.FindStringSubmatch(line); s != nil && !seen[s[2]] {
				flush()
				seen[s[2]] = true
				cur = &Scenario{ID: s[2], Anchor: Slug(h[2]), Title: plain(s[3]), Line: i + 1}
				curLevel = len(s[1])
				f.Scenarios = append(f.Scenarios, cur)
			}
			continue
		}
		if s := reScenRow.FindStringSubmatch(line); s != nil {
			if cur != nil && curLevel > 0 {
				flush()
			}
			if seen[s[2]] {
				continue // a verification table that repeats the ID
			}
			seen[s[2]] = true
			sc := &Scenario{ID: s[2], Anchor: s[1], Title: plain(s[3]), Line: i + 1}
			rest := cells(s[4])
			sc.Covers = uniq(reGoalID.FindAllString(s[4], -1))
			var parts []string
			for _, c := range rest {
				if p := plain(c); p != "" && !reGoalID.MatchString(p) {
					parts = append(parts, p)
				}
			}
			sc.Text = clip(strings.Join(parts, " · "), 320)
			f.Scenarios = append(f.Scenarios, sc)
			continue
		}
		if cur != nil {
			block = append(block, strings.TrimSpace(line))
		}
		if f.Goal == "" {
			for _, l := range reLink.FindAllStringSubmatch(line, -1) {
				if g := reGoalLink.FindStringSubmatch(l[2]); g != nil {
					f.Goal, f.Part, f.goalLine = g[1], g[2], i+1
					break
				}
			}
		}
		if f.StatusText == "" && i < 15 && strings.HasPrefix(strings.TrimSpace(line), "**") {
			f.StatusText = statusParagraph(lines, i)
		}
	}
	flush()
	f.Status = classify(f.StatusText)
	return f, nil
}

func statusParagraph(lines []string, i int) string {
	var p []string
	for ; i < len(lines) && strings.TrimSpace(lines[i]) != ""; i++ {
		p = append(p, strings.TrimSpace(lines[i]))
	}
	return plain(strings.Join(p, " "))
}

// classify maps a Flow's own status paragraph to the index status words.
func classify(text string) string {
	t := strings.ToLower(text)
	for reParens.MatchString(t) {
		t = reParens.ReplaceAllString(t, "")
	}
	lead := strings.TrimSpace(strings.TrimPrefix(t, "status:"))
	for _, w := range []string{"parked", "proposed", "draft"} {
		if strings.HasPrefix(lead, w) {
			return w
		}
	}
	has := func(words ...string) bool {
		for _, w := range words {
			if strings.Contains(t, w) {
				return true
			}
		}
		return false
	}
	switch {
	case t == "":
		return "unstated"
	case has("not approved"):
		return "proposed"
	case has("awaiting", "pending", "not yet accepted", "remains open", "remain open", "is open"):
		return "built"
	case has("owner accepted", "owner-accepted", "complete"):
		return "done"
	case has("implemented"):
		return "built"
	case has("approved", "accepted"):
		return "approved"
	}
	return "unstated"
}

func readOwners(path string, m *Map) error {
	lines, err := readLines(path)
	if err != nil {
		return err
	}
	byID := map[string]*Flow{}
	for _, f := range m.Flows {
		byID[f.ID] = f
	}
	for _, line := range lines {
		if !strings.HasPrefix(line, "|") {
			continue
		}
		cs := cells(line)
		if len(cs) < 2 {
			continue
		}
		goal := ""
		for _, l := range reLink.FindAllStringSubmatch(cs[0], -1) {
			if strings.Contains(l[2], "goals/") {
				goal = strings.TrimSuffix(filepath.Base(l[2]), ".md")
			}
		}
		if goal == "" {
			continue
		}
		for _, l := range reLink.FindAllStringSubmatch(cs[1], -1) {
			if f := byID[strings.TrimSuffix(filepath.Base(l[2]), ".md")]; f != nil {
				f.Owner = goal
			}
		}
	}
	return nil
}

func (m *Map) issue(level, kind, file string, line int, format string, args ...any) {
	m.Issues = append(m.Issues, Issue{level, kind, file, line, fmt.Sprintf(format, args...)})
}

func (m *Map) analyze() {
	flows := map[string]*Flow{}
	scenarios := map[string]*Scenario{}
	scenarioFlow := map[string]string{}
	for _, f := range m.Flows {
		flows[f.ID] = f
		for _, s := range f.Scenarios {
			if prev, ok := scenarioFlow[s.ID]; ok {
				m.issue("error", "duplicate scenario", "flows/"+f.ID+".md", s.Line, "%s is also defined in flows/%s.md", s.ID, prev)
				continue
			}
			scenarios[s.ID] = s
			scenarioFlow[s.ID] = f.ID
		}
		if f.Owner == "" {
			m.issue("warn", "unowned flow", "flows/"+f.ID+".md", 0, "%s is not listed under a Goal in flows/README.md", f.Title)
		}
	}
	goals := map[string]*Goal{}
	for _, g := range m.Goals {
		goals[g.ID] = g
	}
	for _, f := range m.Flows {
		file := "flows/" + f.ID + ".md"
		g := goals[f.Goal]
		switch {
		case f.Goal == "":
			m.issue("warn", "no goal link", file, 0, "%s does not link the Goal part it supports", f.Title)
		case g == nil:
			m.issue("error", "broken goal link", file, f.goalLine, "links to goals/%s.md, which does not exist", f.Goal)
		default:
			var part *Part
			for i := range g.Parts {
				if g.Parts[i].Anchor == f.Part {
					part = &g.Parts[i]
				}
			}
			if f.Part != "" && part == nil {
				m.issue("error", "broken goal link", file, f.goalLine, "links to goals/%s.md#%s, which has no such part", f.Goal, f.Part)
			}
			if f.Owner != "" && f.Owner != f.Goal {
				m.issue("warn", "owner mismatch", file, f.goalLine, "supports %s, but flows/README.md lists it under %s", f.Goal, f.Owner)
			}
			if part != nil && part.State != "" && (f.Status == "built" || f.Status == "done") {
				m.issue("warn", "status mismatch", file, f.goalLine, "the Flow says %s, but Goal part %q is still %s", f.Status, part.Title, part.State)
			}
		}
	}
	criteria := map[string]string{}
	cited := map[string]bool{}
	for _, g := range m.Goals {
		file := "goals/" + g.ID + ".md"
		for _, c := range g.Criteria {
			if prev, ok := criteria[c.ID]; ok {
				m.issue("error", "duplicate criterion", file, c.Line, "%s is also defined in goals/%s.md", c.ID, prev)
			}
			criteria[c.ID] = g.ID
			if len(c.Proofs) == 0 {
				m.issue("error", "unproven criterion", file, c.Line, "%s names no Flow scenario", c.ID)
			}
			c.Proofs = expandRanges(c.Proofs)
			for i := range c.Proofs {
				p := &c.Proofs[i]
				f := flows[p.Flow]
				if f == nil {
					m.issue("error", "missing flow", file, c.Line, "%s links to flows/%s.md, which does not exist", c.ID, p.Flow)
					continue
				}
				cited[f.ID] = true
				if reScenID.MatchString(p.Label) && scenarioFlow[p.Label] == f.ID {
					p.Scenario = p.Label
				} else {
					for _, s := range f.Scenarios {
						if p.Anchor != "" && s.Anchor == p.Anchor {
							p.Scenario = s.ID
						}
					}
				}
				switch {
				case p.Scenario != "":
					p.OK = true
					s := scenarios[p.Scenario]
					s.CitedBy = uniq(append(s.CitedBy, c.ID))
				case reScenID.MatchString(p.Label):
					m.issue("error", "missing scenario", file, c.Line, "%s cites %s, which flows/%s.md does not define", c.ID, p.Label, p.Flow)
				case p.Anchor == "" || f.anchors[p.Anchor]:
					p.OK = true
				default:
					m.issue("error", "broken anchor", file, c.Line, "%s links to flows/%s.md#%s, which has no such heading or anchor", c.ID, p.Flow, p.Anchor)
				}
			}
		}
	}
	for _, f := range m.Flows {
		file := "flows/" + f.ID + ".md"
		if !cited[f.ID] {
			m.issue("info", "uncited flow", file, 0, "No Goal criterion cites %s", f.Title)
		}
		for _, s := range f.Scenarios {
			if scenarioFlow[s.ID] != f.ID {
				continue
			}
			for _, id := range s.Covers {
				if _, ok := criteria[id]; !ok && (f.Status == "parked" || f.Status == "proposed") {
					m.issue("info", "proposed criterion", file, s.Line, "%s covers %s, which this %s Flow proposes and no Goal defines yet", s.ID, id, f.Status)
				} else if !ok {
					m.issue("error", "stale criterion", file, s.Line, "%s covers %s, which no Goal defines", s.ID, id)
				} else if !contains(s.CitedBy, id) {
					level := "warn"
					if f.Status == "parked" || f.Status == "proposed" {
						level = "info"
					}
					m.issue(level, "one-way link", file, s.Line, "%s covers %s, but %s does not cite %s", s.ID, id, id, s.ID)
				}
			}
			if len(s.CitedBy) == 0 && cited[f.ID] {
				m.issue("info", "uncited scenario", file, s.Line, "No Goal criterion cites %s", s.ID)
			}
		}
	}
	sort.SliceStable(m.Issues, func(i, j int) bool {
		return rank(m.Issues[i].Level) < rank(m.Issues[j].Level)
	})
	st := Stats{Goals: len(m.Goals), Flows: len(m.Flows), Scenarios: len(scenarios)}
	for _, g := range m.Goals {
		st.Criteria += len(g.Criteria)
	}
	for _, s := range scenarios {
		if len(s.CitedBy) > 0 {
			st.CitedScenarios++
		}
	}
	for _, is := range m.Issues {
		switch is.Level {
		case "error":
			st.Errors++
		case "warn":
			st.Warnings++
		}
	}
	m.Stats = st
}

var reRange = regexp.MustCompile(`^(F-[A-Z][A-Z0-9-]*-)(\d+)\s+(?:through|to|–|-)\s+(F-[A-Z][A-Z0-9-]*-)(\d+)$`)

// expandRanges turns a label such as "F-GTK-10 through F-GTK-12" into one
// proof per scenario so each one is resolved and drawn.
func expandRanges(in []Proof) []Proof {
	var out []Proof
	for _, p := range in {
		r := reRange.FindStringSubmatch(p.Label)
		if r == nil || r[1] != r[3] {
			out = append(out, p)
			continue
		}
		var from, to int
		fmt.Sscan(r[2], &from)
		fmt.Sscan(r[4], &to)
		for n := from; n <= to && n-from < 50; n++ {
			q := p
			q.Label = fmt.Sprintf("%s%d", r[1], n)
			out = append(out, q)
		}
	}
	return out
}

func rank(level string) int {
	return map[string]int{"error": 0, "warn": 1, "info": 2}[level]
}

func uniq(in []string) []string {
	var out []string
	for _, s := range in {
		if !contains(out, s) {
			out = append(out, s)
		}
	}
	return out
}

func contains(list []string, s string) bool {
	for _, v := range list {
		if v == s {
			return true
		}
	}
	return false
}

func clip(s string, n int) string {
	r := []rune(s)
	if len(r) <= n {
		return s
	}
	return strings.TrimSpace(string(r[:n-1])) + "…"
}
