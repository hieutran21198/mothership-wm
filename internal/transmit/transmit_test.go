package transmit

import (
	"reflect"
	"testing"
)

func TestParseBackendLines(t *testing.T) {
	got := Parse([]string{
		"Monitor: DP-1 Dell Inc. DELL U2723QE",
		"Monitor: eDP-1",
		"Window: Ghostty — ~/mothership (abc123)",
		"Window: Meet (Weekly) (k9)",
		"Window: broken",
		"Something else",
	})
	want := []Source{
		{Line: "Monitor: DP-1 Dell Inc. DELL U2723QE", Kind: Display, Connector: "DP-1", Detail: "Dell Inc. DELL U2723QE"},
		{Line: "Monitor: eDP-1", Kind: Display, Connector: "eDP-1"},
		{Line: "Window: Ghostty — ~/mothership (abc123)", Kind: Window, Title: "Ghostty — ~/mothership", Identifier: "abc123"},
		{Line: "Window: Meet (Weekly) (k9)", Kind: Window, Title: "Meet (Weekly)", Identifier: "k9"},
	}
	if !reflect.DeepEqual(got, want) {
		t.Fatalf("Parse:\n got %+v\nwant %+v", got, want)
	}
}

func TestRequestRoundTrip(t *testing.T) {
	sources := Parse([]string{"Monitor: DP-1 x", "Window: T (id)"})
	got, err := Request(`{"sources":[{"line":"Monitor: DP-1 x","kind":"display","connector":"DP-1","detail":"x"},{"line":"Window: T (id)","kind":"window","title":"T","identifier":"id"}]}`)
	if err != nil || !reflect.DeepEqual(got, sources) {
		t.Fatalf("Request: %+v %v", got, err)
	}
}
