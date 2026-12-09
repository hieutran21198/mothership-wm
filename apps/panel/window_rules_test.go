package main

import (
	"fmt"
	"os"
	"path/filepath"
	"reflect"
	"strings"
	"testing"

	"mothership-wm/internal/userconfig"
)

func TestWindowRulesLoad(t *testing.T) {
	path := filepath.Join(t.TempDir(), "config.json")
	data := `{"window_rules":{"float":[
		{"app_id":"pavucontrol"},
		{"app_id":"brave-browser","title":{"starts_with":"Meet –"}},
		{"app_id":"brave-browser","title":{"contains":"Picture"}},
		{"app_id":"zoom","title":{"is":"Zoom Meeting"}},
		{"app_id":"","title":{"is":"Secret title"}},
		{"app_id":"x","title":{"matches":"Secret title"}},
		{"app_id":"x","title":{"is":""}},
		{"app_id":"x","title":{"is":"a","contains":"b"}},
		"bad"
	]}}`
	if err := os.WriteFile(path, []byte(data), 0o600); err != nil {
		t.Fatal(err)
	}
	doc, _, err := userconfig.Read(path)
	if err != nil {
		t.Fatal(err)
	}
	var warnings []string
	warn := func(f string, a ...any) { warnings = append(warnings, fmt.Sprintf(f, a...)) }
	got := loadWindowRules(doc, warn)
	want := []windowRule{
		{App: "pavucontrol", Cond: ruleAny},
		{App: "brave-browser", Cond: ruleStartsWith, Text: "Meet –"},
		{App: "brave-browser", Cond: ruleContains, Text: "Picture"},
		{App: "zoom", Cond: ruleIs, Text: "Zoom Meeting"},
	}
	if !reflect.DeepEqual(got, want) {
		t.Fatalf("got %+v", got)
	}
	if len(warnings) != 5 {
		t.Fatalf("want 5 warnings, got %v", warnings)
	}
	// Rule text is private: warnings name the rule number only.
	for _, w := range warnings {
		if strings.Contains(w, "Secret") || strings.Contains(w, "brave") {
			t.Fatalf("warning leaks rule text: %q", w)
		}
	}
	if got := loadWindowRules(userconfig.Object{}, warn); got != nil {
		t.Fatalf("missing module: %+v", got)
	}
}

func TestWindowRulesLoadLimit(t *testing.T) {
	entries := make([]string, maxWindowRules+3)
	for i := range entries {
		entries[i] = fmt.Sprintf(`{"app_id":"app-%d"}`, i)
	}
	doc := userconfig.Object{}
	child := userconfig.Object{}
	child["float"] = []byte("[" + strings.Join(entries, ",") + "]")
	_ = doc.Set("window_rules", child)
	var warnings []string
	got := loadWindowRules(doc, func(f string, a ...any) { warnings = append(warnings, f) })
	if len(got) != maxWindowRules || len(warnings) != 1 {
		t.Fatalf("got %d rules, warnings %v", len(got), warnings)
	}
}

func TestWindowRulesValidation(t *testing.T) {
	for _, tc := range []struct {
		label string
		rules []windowRule
		ok    bool
	}{
		{"any needs no text", []windowRule{{App: " app ", Cond: ruleAny, Text: "ignored"}}, true},
		{"blank app", []windowRule{{App: "  ", Cond: ruleAny}}, false},
		{"blank text", []windowRule{{App: "app", Cond: ruleIs, Text: "  "}}, false},
		{"unknown condition", []windowRule{{App: "app", Cond: 4, Text: "x"}}, false},
		{"long app", []windowRule{{App: strings.Repeat("a", maxRuleAppID+1)}}, false},
		{"long text", []windowRule{{App: "app", Cond: ruleContains, Text: strings.Repeat("t", maxRuleText+1)}}, false},
		{"invalid utf8", []windowRule{{App: "app", Cond: ruleContains, Text: "\xff"}}, false},
		{"too many", make([]windowRule, maxWindowRules+1), false},
	} {
		got, err := validWindowRules(tc.rules)
		if (err == nil) != tc.ok {
			t.Errorf("%s: err %v", tc.label, err)
		}
		if tc.ok && (got[0].App != "app" || got[0].Text != "") {
			t.Errorf("%s: normalized %+v", tc.label, got[0])
		}
	}
}

func TestWindowRulesSave(t *testing.T) {
	path := filepath.Join(t.TempDir(), "config.json")
	if err := os.WriteFile(path, []byte(`{"home":{"default_node":false},"window_rules":{"other":1}}`), 0o600); err != nil {
		t.Fatal(err)
	}
	var p panelPreferences
	rules := []windowRule{
		{App: "brave-browser", Cond: ruleStartsWith, Text: "Meet –"},
		{App: "pavucontrol", Cond: ruleAny},
	}
	if err := p.saveWindowRules(path, rules); err != nil {
		t.Fatal(err)
	}
	data, _ := os.ReadFile(path)
	for _, want := range []string{`"default_node": false`, `"other": 1`, `"app_id": "brave-browser"`,
		`"starts_with": "Meet –"`, `"app_id": "pavucontrol"`} {
		if !strings.Contains(string(data), want) {
			t.Fatalf("saved file lacks %s:\n%s", want, data)
		}
	}
	if strings.Count(string(data), `"title"`) != 1 {
		t.Fatalf("Any must omit the title:\n%s", data)
	}
	doc, _, _ := userconfig.Read(path)
	if got := loadWindowRules(doc, func(string, ...any) { t.Fatal("unexpected warning") }); !reflect.DeepEqual(got, rules) {
		t.Fatalf("round trip %+v", got)
	}
	if !reflect.DeepEqual(p.windowRules, rules) {
		t.Fatalf("preferences not updated: %+v", p.windowRules)
	}
	if err := p.saveWindowRules(path, []windowRule{{App: "", Cond: ruleAny}}); err != errWindowRuleFields {
		t.Fatalf("invalid save: %v", err)
	}
	if err := p.saveWindowRules(path, nil); err != nil {
		t.Fatal(err)
	}
	data, _ = os.ReadFile(path)
	if strings.Contains(string(data), "float") || !strings.Contains(string(data), `"other": 1`) {
		t.Fatalf("empty table must remove only float:\n%s", data)
	}
	if err := os.WriteFile(path, []byte(`{"window_rules":{"float":[{"app_id":"a"}]}}`), 0o600); err != nil {
		t.Fatal(err)
	}
	if err := p.saveWindowRules(path, nil); err != nil {
		t.Fatal(err)
	}
	data, _ = os.ReadFile(path)
	if strings.Contains(string(data), "window_rules") {
		t.Fatalf("empty module must be removed:\n%s", data)
	}
}
