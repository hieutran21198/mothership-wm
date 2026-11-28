package main

import (
	"math"
	"testing"
)

// feed runs seconds of a generated signal and returns every frame.
func feed(a *bassAnalyzer, seconds float64, signal func(t float64) float64) []bassFrame {
	var frames []bassFrame
	hop := make([]float32, bassHop)
	n := int(seconds * bassRate)
	for start := 0; start+bassHop <= n; start += bassHop {
		for i := range hop {
			hop[i] = float32(signal(float64(start+i) / bassRate))
		}
		frames = append(frames, a.frame(hop))
	}
	return frames
}

func TestBassAnalyzerSeparatesLowAndHighTones(t *testing.T) {
	low := feed(newBassAnalyzer(), 1, func(t float64) float64 { return .3 * math.Sin(2*math.Pi*60*t) })
	last := low[len(low)-1]
	if last.Sub < .8 || last.Bands[0] < .6 || last.Bands[bassBands-1] > .3 {
		t.Fatalf("60 Hz tone: sub %.2f, lowest band %.2f, highest band %.2f", last.Sub, last.Bands[0], last.Bands[bassBands-1])
	}
	high := feed(newBassAnalyzer(), 1, func(t float64) float64 { return .3 * math.Sin(2*math.Pi*2500*t) })
	last = high[len(high)-1]
	if last.Sub > .2 || last.Bands[bassBands-2] < .6 {
		t.Fatalf("2.5 kHz tone: sub %.2f, upper band %.2f", last.Sub, last.Bands[bassBands-2])
	}
}

func TestBassAnalyzerCountsKicksNotSteadyBass(t *testing.T) {
	// A decaying 55 Hz thump every half second over a quiet hi-hat bed.
	kickTrack := func(t float64) float64 {
		age := math.Mod(t, .5)
		return .6*math.Exp(-age*14)*math.Sin(2*math.Pi*55*age) + .03*math.Sin(2*math.Pi*3000*t)
	}
	kicks := 0
	for _, f := range feed(newBassAnalyzer(), 4, kickTrack) {
		if f.Kick > 0 {
			kicks++
		}
	}
	if kicks < 7 || kicks > 9 {
		t.Fatalf("detected %d kicks in 8 beats", kicks)
	}
	steady := 0
	frames := feed(newBassAnalyzer(), 4, func(t float64) float64 { return .4 * math.Sin(2*math.Pi*70*t) })
	for _, f := range frames[10:] {
		if f.Kick > 0 {
			steady++
		}
	}
	if steady != 0 {
		t.Fatalf("steady bass produced %d kicks", steady)
	}
}

func TestBassAnalyzerFollowsTrackLoudnessAndSilence(t *testing.T) {
	quiet := feed(newBassAnalyzer(), 1, func(t float64) float64 { return .02 * math.Sin(2*math.Pi*60*t) })
	if s := quiet[len(quiet)-1].Sub; s < .8 {
		t.Fatalf("quiet 60 Hz tone sub %.2f; levels should follow the track's loudness", s)
	}
	silent := feed(newBassAnalyzer(), .5, func(float64) float64 { return 0 })
	if f := silent[len(silent)-1]; f.Sub != 0 || f.Kick != 0 || f.Bands[4] != 0 {
		t.Fatalf("silence produced %+v", f)
	}
}

func TestMusicCaptureTargetsPicksOneAudibleStreamPerNode(t *testing.T) {
	music := func(s audioStream) bool { return s.Properties["media.role"] == "music" }
	stream := func(index uint32, role string, mute, corked bool) audioStream {
		return audioStream{Index: index, Mute: mute, Corked: corked, Properties: map[string]string{"media.role": role}}
	}
	routed := []nodeAudioStream{
		{stream: stream(9, "music", false, false), node: "Studio"},
		{stream: stream(4, "music", false, false), node: "Studio"},
		{stream: stream(2, "phone", false, false), node: "Ops"},
		{stream: stream(3, "music", true, false), node: "Lounge"},
		{stream: stream(5, "music", false, true), node: "Mail"},
		{stream: stream(6, "music", false, false), node: defaultAudioNode},
	}
	got := musicCaptureTargets(routed, music)
	if len(got) != 1 || got["Studio"] != 4 {
		t.Fatalf("targets %v, want only Studio on stream 4", got)
	}
}
