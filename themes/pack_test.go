package themes

import (
	"bytes"
	"testing"
)

func TestManifest(t *testing.T) {
	for _, tc := range []struct{ old, new string }{
		{`"schema": 1`, `"schema": 8`}, {`"metal":`, `"meatl":`}, {`"glass"`, `"unsupported"`}, {`"classic"`, `"../classic"`}, {`"Chakra Petch"`, `"invalid; font"`}, {`"gtk_scheme"`, `"unknown_field"`},
	} {
		data := bytes.Replace(classicManifest, []byte(tc.old), []byte(tc.new), 1)
		if bytes.Equal(data, classicManifest) {
			t.Fatalf("fixture missing %s", tc.old)
		}
		if _, err := parse(data); err == nil {
			t.Errorf("accepted %s", tc.new)
		}
	}
	for _, id := range []string{"classic", "atlas"} {
		p, err := Load(id)
		if err != nil || p.ID != id {
			t.Fatal(id, err)
		}
	}
}
