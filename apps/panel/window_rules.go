package main

import (
	"encoding/json"
	"errors"
	"fmt"
	"strings"
	"unicode/utf8"

	"mothership-wm/internal/userconfig"
)

// Window Rules float chosen windows when they open. The Panel owns the saved
// table as `window_rules.float` in the user configuration and sends it only
// to the WM. Title text is private: warnings name the rule number, never its
// app ID or title.
const (
	ruleAny = iota
	ruleContains
	ruleStartsWith
	ruleIs
)

const (
	maxWindowRules = 32
	maxRuleAppID   = 255 // bytes; the WM keeps 256 with the terminator
	maxRuleText    = 511
)

var ruleConditionKeys = [...]string{ruleContains: "contains", ruleStartsWith: "starts_with", ruleIs: "is"}

type windowRule struct {
	App  string
	Cond int
	Text string
}

type savedWindowRule struct {
	AppID string            `json:"app_id"`
	Title map[string]string `json:"title,omitempty"`
}

var errWindowRuleFields = errors.New("Each rule needs an app ID, and title text unless the condition is Any.")

// validWindowRules checks a table before it is written or sent. App IDs are
// trimmed; title text is kept as typed because the match is exact.
func validWindowRules(rules []windowRule) ([]windowRule, error) {
	if len(rules) > maxWindowRules {
		return nil, fmt.Errorf("At most %d rules can be saved.", maxWindowRules)
	}
	out := make([]windowRule, 0, len(rules))
	for i, r := range rules {
		app := strings.TrimSpace(r.App)
		if r.Cond < ruleAny || r.Cond > ruleIs {
			return nil, fmt.Errorf("Rule %d has an unknown title condition.", i+1)
		}
		if app == "" || (r.Cond != ruleAny && strings.TrimSpace(r.Text) == "") {
			return nil, errWindowRuleFields
		}
		if r.Cond == ruleAny {
			r.Text = ""
		}
		if len(app) > maxRuleAppID || len(r.Text) > maxRuleText {
			return nil, fmt.Errorf("Rule %d is too long.", i+1)
		}
		if !utf8.ValidString(app) || !utf8.ValidString(r.Text) ||
			strings.ContainsRune(app, 0) || strings.ContainsRune(r.Text, 0) {
			return nil, fmt.Errorf("Rule %d has text that cannot be saved.", i+1)
		}
		out = append(out, windowRule{App: app, Cond: r.Cond, Text: r.Text})
	}
	return out, nil
}

// loadWindowRules reads `window_rules.float`. An invalid entry warns by its
// number and is skipped; the rest still apply.
func loadWindowRules(doc userconfig.Object, warn func(string, ...any)) []windowRule {
	obj, err := doc.Child("window_rules")
	if err != nil {
		warn("window_rules: expected an object")
		return nil
	}
	raw, ok := obj["float"]
	if !ok {
		return nil
	}
	var entries []json.RawMessage
	if err := json.Unmarshal(raw, &entries); err != nil {
		warn("window_rules.float: expected a list of rules")
		return nil
	}
	var rules []windowRule
	for i, entry := range entries {
		if len(rules) == maxWindowRules {
			warn("window_rules.float: only the first %d rules apply", maxWindowRules)
			break
		}
		var saved savedWindowRule
		if err := json.Unmarshal(entry, &saved); err != nil {
			warn("window_rules.float rule %d: expected app_id and an optional title condition", i+1)
			continue
		}
		r := windowRule{App: saved.AppID, Cond: ruleAny}
		if len(saved.Title) > 1 {
			warn("window_rules.float rule %d: title needs one of contains, starts_with or is", i+1)
			continue
		}
		known := true
		for key, text := range saved.Title {
			known = false
			for cond, name := range ruleConditionKeys {
				if name != "" && name == key {
					r.Cond, r.Text, known = cond, text, true
				}
			}
		}
		if !known {
			warn("window_rules.float rule %d: title needs one of contains, starts_with or is", i+1)
			continue
		}
		valid, err := validWindowRules([]windowRule{r})
		if err != nil {
			warn("window_rules.float rule %d: needs an app ID, title text unless any title, and fewer than %d bytes", i+1, maxRuleText+1)
			continue
		}
		rules = append(rules, valid[0])
	}
	return rules
}

// saveWindowRules replaces the saved table and keeps other modules intact.
// An empty table removes the module.
func (p *panelPreferences) saveWindowRules(path string, rules []windowRule) error {
	rules, err := validWindowRules(rules)
	if err != nil {
		return err
	}
	doc, _, err := userconfig.Read(path)
	if err != nil {
		return err
	}
	obj, err := doc.Child("window_rules")
	if err != nil {
		return err
	}
	if len(rules) == 0 {
		delete(obj, "float")
	} else {
		saved := make([]savedWindowRule, len(rules))
		for i, r := range rules {
			saved[i].AppID = r.App
			if r.Cond != ruleAny {
				saved[i].Title = map[string]string{ruleConditionKeys[r.Cond]: r.Text}
			}
		}
		if err := obj.Set("float", saved); err != nil {
			return err
		}
	}
	if len(obj) == 0 {
		delete(doc, "window_rules")
	} else if err := doc.Set("window_rules", obj); err != nil {
		return err
	}
	if err := userconfig.Write(path, doc); err != nil {
		return err
	}
	p.windowRules = rules
	return nil
}
