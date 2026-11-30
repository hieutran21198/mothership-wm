package main

import (
	"math"
	"testing"
)

func TestMediaStreamRequiresOneOwnedAudibleStream(t *testing.T) {
	stream := func(index uint32, pid string, mute bool) audioStream {
		return audioStream{Index: index, Mute: mute, Properties: map[string]string{
			"application.process.id": pid,
		}}
	}
	parent := func(pid int) int {
		if pid == 21 || pid == 22 {
			return 20
		}
		return 1
	}
	one := []audioStream{stream(4, "21", false), stream(5, "22", true), stream(6, "30", false)}
	if key, ok := mediaStream(one, 20, parent); !ok || key.Index != 4 {
		t.Fatalf("got %+v, %t for uniquely owned stream", key, ok)
	}
	one[1].Mute = false
	if _, ok := mediaStream(one, 20, parent); ok {
		t.Fatal("selected a stream with ambiguous ownership")
	}
	if _, ok := mediaStream(one, 40, parent); ok {
		t.Fatal("selected audio from another player")
	}
}

func TestMediaSpectrumFollowsFrequenciesAndSilence(t *testing.T) {
	peak := func(hz float64) int {
		a := newMediaAnalyzer()
		samples := make([]float32, 1600)
		for i := range samples {
			samples[i] = float32(.3 * math.Sin(2*math.Pi*hz*float64(i)/bassRate))
		}
		frame := a.frame(samples)
		bands := frame[:mediaBands]
		max := 0
		for i, band := range bands {
			if band > bands[max] {
				max = i
			}
		}
		clear(samples)
		if silence := a.frame(samples); silence != ([mediaLevels]float64{}) {
			t.Fatalf("silence retained frequency energy: %v", silence)
		}
		return max
	}
	if low, high := peak(110), peak(2100); low > 8 || high < 17 {
		t.Fatalf("frequency peaks sorted incorrectly: bass=%d, treble=%d", low, high)
	}
}

func TestMediaSpectrumCarriesSubBassAndKicks(t *testing.T) {
	run := func(seconds float64, signal func(t float64) float64) [][mediaLevels]float64 {
		a := newMediaAnalyzer()
		var frames [][mediaLevels]float64
		hop := make([]float32, bassHop)
		for start := 0; start+bassHop <= int(seconds*bassRate); start += bassHop {
			for i := range hop {
				hop[i] = float32(signal(float64(start+i) / bassRate))
			}
			frames = append(frames, a.frame(hop))
		}
		return frames
	}
	// A decaying 55 Hz thump every half second over a quiet hi-hat bed.
	kicks := 0
	for _, f := range run(4, func(t float64) float64 {
		age := math.Mod(t, .5)
		return .6*math.Exp(-age*14)*math.Sin(2*math.Pi*55*age) + .03*math.Sin(2*math.Pi*3000*t)
	}) {
		if f[mediaKick] > 0 {
			kicks++
		}
	}
	if kicks < 7 || kicks > 9 {
		t.Fatalf("detected %d kicks in 8 beats", kicks)
	}
	steady := run(1, func(t float64) float64 { return .3 * math.Sin(2*math.Pi*60*t) })
	if last := steady[len(steady)-1]; last[mediaSub] < .8 || last[mediaKick] != 0 {
		t.Fatalf("steady 60 Hz tone: sub %.2f, kick %.2f", last[mediaSub], last[mediaKick])
	}
}
