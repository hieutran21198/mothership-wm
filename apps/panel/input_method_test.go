package main

import "testing"

func TestParseFcitxReport(t *testing.T) {
	text := "method\tkeyboard-us\tEnglish (US)\ten\ten\n" +
		"method\tunikey\tUnikey\tVN\tvi\n" +
		"method\t\tbroken\tx\tx\n" +
		"garbage line\n" +
		"current\tunikey\n"
	r := parseFcitxReport(text)
	if r.current != "unikey" || len(r.methods) != 2 {
		t.Fatalf("report = %+v", r)
	}
	if r.methods[1] != (fcitxMethod{"unikey", "Unikey", "VN", "vi"}) {
		t.Fatalf("method = %+v", r.methods[1])
	}
	if got := parseFcitxReport(""); got.current != "" || len(got.methods) != 0 {
		t.Fatalf("empty report = %+v", got)
	}
}

func TestMethodLabel(t *testing.T) {
	for _, c := range []struct {
		method fcitxMethod
		want   string
	}{
		{fcitxMethod{unique: "keyboard-us", label: "en", language: "en"}, "EN"},
		{fcitxMethod{unique: "lotus", label: "vi", language: "vi"}, "VI"},
		{fcitxMethod{unique: "keyboard-us-intl", label: "en (intl)"}, "EN"},
		{fcitxMethod{unique: "pinyin", label: "拼", language: "zh_CN"}, "拼"},
		{fcitxMethod{unique: "m17n_vi_telex", label: "Telex"}, "TEL"},
		{fcitxMethod{unique: "x", label: "", language: "de"}, "DE"},
		{fcitxMethod{unique: "keyboard-fr", label: " ", language: ""}, "FR"},
		{fcitxMethod{unique: "", label: "—", language: ""}, ""},
	} {
		if got := methodLabel(c.method); got != c.want {
			t.Errorf("methodLabel(%+v) = %q, want %q", c.method, got, c.want)
		}
	}
}

func TestInputMethodKeycap(t *testing.T) {
	group := []fcitxMethod{
		{"keyboard-us", "English", "en", "en"},
		{"unikey", "Vietnamese (Unikey)", "vi", "vi"},
		{"pinyin", "Pinyin", "拼", "zh_CN"},
	}
	got := fcitxReport{current: "unikey", methods: group}.keycap()
	want := inputMethodKeycap{"VI", "Input method: Vietnamese (Unikey). Activate to switch.", "pinyin"}
	if got != want {
		t.Fatalf("keycap = %+v, want %+v", got, want)
	}
	// The last method wraps to the first.
	if got := (fcitxReport{current: "pinyin", methods: group}).keycap(); got.next != "keyboard-us" {
		t.Fatalf("wrap = %+v", got)
	}
	// A group of one shows the label without the switch action.
	one := fcitxReport{current: "keyboard-us", methods: group[:1]}.keycap()
	if one != (inputMethodKeycap{"EN", "Input method: English.", ""}) {
		t.Fatalf("single = %+v", one)
	}
	// Never a method Fcitx did not report in the group.
	if got := (fcitxReport{current: "mozc", methods: group}).keycap(); got != (inputMethodKeycap{}) {
		t.Fatalf("unknown current = %+v", got)
	}
	if got := (fcitxReport{}).keycap(); got != (inputMethodKeycap{}) {
		t.Fatalf("gone = %+v", got)
	}
}
