package main

import (
	"encoding/json"
	"reflect"
	"strings"
	"testing"
	"time"
)

const pactlCaptureSources = `[
 {"index":64,"name":"alsa_output.pci-0000_08_00.1.hdmi-stereo.monitor","properties":{"device.class":"monitor"}},
 {"index":66,"name":"alsa_input.pci-0000_0a_00.4.analog-stereo","monitor_of_sink":"n/a","properties":{"device.class":"sound"}}
]`

const pactlCaptureOutputs = `[
 {"index":1,"source":66,"corked":false,"properties":{"application.name":"Firefox","application.process.id":"500","application.process.binary":"firefox"}},
 {"index":2,"source":66,"corked":true,"properties":{"application.name":"Paused Recorder","application.process.id":"501"}},
 {"index":3,"source":64,"corked":false,"properties":{"application.name":"Other monitor","application.process.id":"502"}},
 {"index":4,"source":66,"corked":false,"properties":{"application.name":"parec","application.process.id":"900","stream.capture.sink":"true"}},
 {"index":5,"source":66,"corked":false,"properties":{"application.name":"parec","application.process.id":"901"}},
 {"index":6,"source":66,"corked":false,"properties":{"application.process.binary":"arecord","application.process.id":"502"}}
]`

func TestMicCapturesExcludeMonitorsCorkedAndOwn(t *testing.T) {
	own := func(pid int) bool { return pid == 901 }
	got, err := micCaptures([]byte(pactlCaptureOutputs), []byte(pactlCaptureSources), own)
	if err != nil {
		t.Fatal(err)
	}
	want := []capture{{"Firefox", captureMic, 500}, {"arecord", captureMic, 502}}
	if !reflect.DeepEqual(got, want) {
		t.Fatalf("micCaptures = %#v, want %#v", got, want)
	}
	if _, err := micCaptures([]byte("nope"), []byte("[]"), nil); err == nil {
		t.Fatal("accepted unreadable source-outputs")
	}
}

func TestCaptureEventWatchesSourceOutputs(t *testing.T) {
	for line, want := range map[string]bool{
		"Event 'new' on source-output #1701":    true,
		"Event 'remove' on source-output #1701": true,
		"Event 'change' on source #66":          true,
		"Event 'change' on server #4294967295":  true,
		"Event 'new' on sink-input #300":        false,
		"Event 'change' on sink #52":            false,
		"Event 'change' on client #12":          false,
	} {
		if got := captureEvent(line); got != want {
			t.Errorf("captureEvent(%q) = %v", line, got)
		}
	}
	// The device watch keeps ignoring stream events.
	if deviceEvent("Event 'new' on source-output #1701") {
		t.Error("deviceEvent reacted to a source-output")
	}
}

const pwDumpCamera = `[
 {"id":40,"type":"PipeWire:Interface:Node","info":{"state":"running","props":{"media.class":"Video/Source","device.api":"v4l2","node.name":"v4l2_input.pci-0000_00_14.0-usb-0_1_1.0"}}},
 {"id":41,"type":"PipeWire:Interface:Node","info":{"state":"running","props":{"media.class":"Video/Source","node.name":"xdpw_screencast"}}},
 {"id":50,"type":"PipeWire:Interface:Client","info":{"props":{"application.name":"Meeting","application.process.id":700}}},
 {"id":51,"type":"PipeWire:Interface:Node","info":{"state":"running","props":{"media.class":"Stream/Input/Video","client.id":50}}},
 {"id":52,"type":"PipeWire:Interface:Node","info":{"state":"running","props":{"media.class":"Stream/Input/Video","application.name":"Recorder","application.process.id":"701"}}},
 {"id":53,"type":"PipeWire:Interface:Node","info":{"state":"paused","props":{"media.class":"Stream/Input/Video","application.name":"Idle","application.process.id":"702"}}},
 {"id":60,"type":"PipeWire:Interface:Link","info":{"output-node-id":40,"input-node-id":51,"state":"active"}},
 {"id":61,"type":"PipeWire:Interface:Link","info":{"output-node-id":40,"input-node-id":51,"state":"active"}},
 {"id":62,"type":"PipeWire:Interface:Link","info":{"output-node-id":41,"input-node-id":52,"state":"active"}},
 {"id":63,"type":"PipeWire:Interface:Link","info":{"output-node-id":40,"input-node-id":53,"state":"paused"}},
 {"id":70,"type":"PipeWire:Interface:Port","info":{"props":{}}}
]`

func TestCameraCapturesFollowActiveCameraLinks(t *testing.T) {
	var batch []pwObject
	if err := json.Unmarshal([]byte(pwDumpCamera), &batch); err != nil {
		t.Fatal(err)
	}
	g := pwGraph{}
	if !g.apply(batch) {
		t.Fatal("first batch reported no change")
	}
	if _, ok := g[70]; ok {
		t.Error("kept a port")
	}
	got := g.cameraCaptures(nil)
	// Two links from the camera to Meeting; the screen cast and the paused
	// link do not count.
	if len(got) != 2 || got[0] != (capture{"Meeting", captureCam, got[0].PID}) || got[1] != got[0] {
		t.Fatalf("cameraCaptures = %#v", got)
	}
	if got := g.cameraCaptures(func(pid int) bool { return pid == 700 }); len(got) != 0 {
		t.Fatalf("own process counted: %#v", got)
	}
	var removal []pwObject
	_ = json.Unmarshal([]byte(`[{"id":60,"info":null},{"id":61,"info":null}]`), &removal)
	if !g.apply(removal) || len(g.cameraCaptures(nil)) != 0 {
		t.Fatal("removed links still capture")
	}
	if g.apply([]pwObject{{ID: 71, Type: "PipeWire:Interface:Port", Info: &pwInfo{}}}) {
		t.Error("a port update asked for a recompute")
	}
}

func TestCaptureGroupsOrderAndRing(t *testing.T) {
	var tr captureTracker
	t0 := time.Unix(100, 0)
	groups, started := tr.groups([]capture{{App: "Browser", Kind: captureMic}}, t0)
	if !started || len(groups) != 1 || groups[0].App != "Browser" {
		t.Fatalf("first = %#v %v", groups, started)
	}
	groups, started = tr.groups([]capture{{App: "Browser", Kind: captureMic}, {App: "Meeting", Kind: captureCam}, {App: "Meeting", Kind: captureMic}}, t0.Add(time.Second))
	if !started || len(groups) != 2 || groups[0].App != "Meeting" || groups[0].Kinds != captureMic|captureCam {
		t.Fatalf("second = %#v %v", groups, started)
	}
	if _, started = tr.groups([]capture{{App: "Browser", Kind: captureMic}, {App: "Meeting", Kind: captureCam}}, t0.Add(2*time.Second)); started {
		t.Error("a continuing capture rang again")
	}
	if groups, _ = tr.groups(nil, t0.Add(3*time.Second)); len(groups) != 0 || len(tr.since) != 0 {
		t.Fatalf("cleared = %#v %v", groups, tr.since)
	}
	if _, started = tr.groups([]capture{{App: "Browser", Kind: captureMic}}, t0.Add(4*time.Second)); !started {
		t.Error("a restarted capture did not ring")
	}
}

func TestStatusItemsCollapseAndSpeech(t *testing.T) {
	one := []captureGroup{{App: "Browser", Kinds: captureMic}}
	if got := statusItems(one); !reflect.DeepEqual(got, []statusItem{{"MIC", "Browser"}}) {
		t.Fatalf("one = %#v", got)
	}
	if got := statusSpeech(one, true); got != "Microphone in use by Browser. Open Systems." {
		t.Fatalf("home speech = %q", got)
	}
	if got := statusSpeech(one, false); got != "Microphone in use by Browser." {
		t.Fatalf("node speech = %q", got)
	}
	two := []captureGroup{{App: "Meeting", Kinds: captureMic | captureCam}, {App: "Browser", Kinds: captureMic}}
	if got := statusItems(two); !reflect.DeepEqual(got, []statusItem{{"MIC + CAM", "Meeting"}, {"MIC", "Browser"}}) {
		t.Fatalf("two = %#v", got)
	}
	three := append(two, captureGroup{App: "Cam", Kinds: captureCam})
	if got := statusItems(three); !reflect.DeepEqual(got, []statusItem{{"MIC + CAM", "Meeting"}, {"MIC + CAM", "+2 apps"}}) {
		t.Fatalf("three = %#v", got)
	}
	speech := statusSpeech(three, false)
	for _, part := range []string{"Microphone and camera in use by Meeting.", "Microphone in use by Browser.", "Camera in use by Cam."} {
		if !strings.Contains(speech, part) {
			t.Errorf("speech %q lacks %q", speech, part)
		}
	}
	if got := statusSpeech(nil, true); got != "" {
		t.Errorf("empty speech = %q", got)
	}
}

func TestStatusPostAndSystemsLine(t *testing.T) {
	one := []captureGroup{{App: "Bro\twser", Kinds: captureMic}}
	want := "ring\t1\nitem\tMIC\tBro wser\nhome\tMicrophone in use by Bro wser. Open Systems.\nnode\tMicrophone in use by Bro wser.\n"
	if got := statusPost(one, true); got != want {
		t.Fatalf("post = %q", got)
	}
	if got := statusPost(nil, true); got != "ring\t0\nhome\t\nnode\t\n" {
		t.Fatalf("empty post = %q", got)
	}
	if got := systemsCaptureLine([]captureGroup{{App: "Meeting", Kinds: captureMic | captureCam}}, ""); got != "In use by Meeting (microphone and camera)" {
		t.Fatalf("line = %q", got)
	}
	if got := systemsCaptureLine(nil, "pw-dump not found"); got != "Camera watch unavailable: pw-dump not found" {
		t.Fatalf("failure line = %q", got)
	}
	if got := systemsCaptureLine(nil, ""); got != "" {
		t.Fatalf("idle line = %q", got)
	}
}
