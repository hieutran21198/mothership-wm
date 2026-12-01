package main

import (
	"fmt"
	"strings"
	"unicode"
)

// Input method keycap: Fcitx 5 owns the current method; the Panel keeps the
// last label Fcitx reported. See
// docs/software-knowledges/flows/switch-input-method-from-panel.md.

type fcitxMethod struct {
	unique, name, label, language string
}

// fcitxReport is one read: the current group's methods in group order and
// the current method. fcitx-bus.c writes it as tab-separated lines.
type fcitxReport struct {
	current string
	methods []fcitxMethod
}

func parseFcitxReport(text string) fcitxReport {
	var r fcitxReport
	for _, line := range strings.Split(text, "\n") {
		f := strings.Split(line, "\t")
		switch {
		case len(f) == 2 && f[0] == "current":
			r.current = f[1]
		case len(f) == 5 && f[0] == "method" && f[1] != "":
			r.methods = append(r.methods, fcitxMethod{f[1], f[2], f[3], f[4]})
		}
	}
	return r
}

// methodLabel is the method's short label from Fcitx, upper case and at
// most three letters: "en" is EN, "vi (telex)" is VI. Fcitx always gives a
// label; the language and the name are only fallbacks.
func methodLabel(m fcitxMethod) string {
	for _, source := range []string{m.label, m.language, strings.TrimPrefix(m.unique, "keyboard-")} {
		words := strings.Fields(source)
		if len(words) == 0 {
			continue
		}
		var out []rune
		for _, r := range words[0] {
			if unicode.IsLetter(r) || unicode.IsDigit(r) {
				out = append(out, unicode.ToUpper(r))
			}
			if len(out) == 3 {
				break
			}
		}
		if len(out) > 0 {
			return string(out)
		}
	}
	return ""
}

type inputMethodKeycap struct {
	label, accessible, next string
}

// keycap shows the current method only when Fcitx reported it in the
// current group. A click selects the next method in group order, wrapping;
// a group of one has no switch action.
func (r fcitxReport) keycap() inputMethodKeycap {
	at := -1
	for i, m := range r.methods {
		if m.unique == r.current {
			at = i
			break
		}
	}
	if at < 0 {
		return inputMethodKeycap{}
	}
	m := r.methods[at]
	label := methodLabel(m)
	if label == "" {
		return inputMethodKeycap{}
	}
	name := strings.TrimSpace(m.name)
	if name == "" {
		name = label
	}
	if len(r.methods) < 2 {
		return inputMethodKeycap{label: label, accessible: fmt.Sprintf("Input method: %s.", name)}
	}
	return inputMethodKeycap{label: label,
		accessible: fmt.Sprintf("Input method: %s. Activate to switch.", name),
		next:       r.methods[(at+1)%len(r.methods)].unique}
}
