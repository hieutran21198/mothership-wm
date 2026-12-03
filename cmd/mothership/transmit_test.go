package main

import (
	"bytes"
	"strings"
	"testing"
)

func TestTransmitPickRefusesEmptyInput(t *testing.T) {
	var out, errOut bytes.Buffer
	if code := transmitPick([]string{"/nonexistent"}, strings.NewReader("junk\n"), &out, &errOut); code != 1 || out.Len() != 0 {
		t.Fatalf("code %d out %q", code, out.String())
	}
	if code := transmitPick(nil, strings.NewReader(""), &out, &errOut); code != 2 {
		t.Fatalf("usage code %d", code)
	}
	// An unreachable picker is an error, never a silent selection.
	out.Reset()
	if code := transmitPick([]string{"/nonexistent/sock"}, strings.NewReader("Monitor: DP-1\n"), &out, &errOut); code != 1 || out.Len() != 0 {
		t.Fatalf("code %d out %q", code, out.String())
	}
}
