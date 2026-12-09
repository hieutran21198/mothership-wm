// knowledge-map draws Mothership's Goals and Flows as one HTML page and
// reports broken or one-way links between criteria and Flow scenarios.
package main

import (
	_ "embed"
	"encoding/json"
	"flag"
	"fmt"
	"os"
	"path/filepath"
	"strings"
)

//go:embed report.html
var page string

func main() {
	root := flag.String("root", ".", "repository root")
	out := flag.String("o", "", "write the HTML map to this file")
	check := flag.Bool("check", false, "exit 1 when the knowledge has errors")
	verbose := flag.Bool("v", false, "also print warnings and info")
	flag.Parse()

	m, err := Load(*root)
	if err != nil {
		fmt.Fprintln(os.Stderr, "knowledge-map:", err)
		os.Exit(1)
	}
	if *out != "" {
		if err := write(m, *out); err != nil {
			fmt.Fprintln(os.Stderr, "knowledge-map:", err)
			os.Exit(1)
		}
	}
	report(m, *verbose)
	if *out != "" {
		abs, _ := filepath.Abs(*out)
		fmt.Println("map:", abs)
	}
	if *check && m.Stats.Errors > 0 {
		os.Exit(1)
	}
}

// normalize gives the page empty lists instead of JSON null.
func normalize(m *Map) {
	if m.Issues == nil {
		m.Issues = []Issue{}
	}
	if m.Flows == nil {
		m.Flows = []*Flow{}
	}
	for _, f := range m.Flows {
		if f.Scenarios == nil {
			f.Scenarios = []*Scenario{}
		}
	}
	for _, g := range m.Goals {
		if g.Parts == nil {
			g.Parts = []Part{}
		}
		if g.Criteria == nil {
			g.Criteria = []*Criterion{}
		}
		for _, c := range g.Criteria {
			if c.Proofs == nil {
				c.Proofs = []Proof{}
			}
		}
	}
}

func write(m *Map, path string) error {
	normalize(m)
	data, err := json.Marshal(m)
	if err != nil {
		return err
	}
	// Keep "</script>" in document text from closing the data block.
	js := strings.ReplaceAll(string(data), "</", `<\/`)
	html := strings.Replace(page, "/*DATA*/null", js, 1)
	if err := os.MkdirAll(filepath.Dir(path), 0o755); err != nil {
		return err
	}
	return os.WriteFile(path, []byte(html), 0o644)
}

func report(m *Map, verbose bool) {
	s := m.Stats
	fmt.Printf("%d Goals, %d criteria, %d Flows, %d scenarios (%d cited by a criterion)\n",
		s.Goals, s.Criteria, s.Flows, s.Scenarios, s.CitedScenarios)
	info := 0
	for _, is := range m.Issues {
		if is.Level == "info" {
			info++
		}
		if is.Level == "error" || verbose {
			loc := is.File
			if is.Line > 0 {
				loc = fmt.Sprintf("%s:%d", is.File, is.Line)
			}
			fmt.Printf("%-5s %s: %s\n", is.Level, loc, is.Message)
		}
	}
	fmt.Printf("%d errors, %d warnings, %d info\n", s.Errors, s.Warnings, info)
}
