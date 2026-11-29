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
		bands := a.frame(samples)
		max := 0
		for i, band := range bands {
			if band > bands[max] {
				max = i
			}
		}
		clear(samples)
		if silence := a.frame(samples); silence != ([mediaBands]float64{}) {
			t.Fatalf("silence retained frequency energy: %v", silence)
		}
		return max
	}
	if low, high := peak(110), peak(2100); low > 8 || high < 17 {
		t.Fatalf("frequency peaks sorted incorrectly: bass=%d, treble=%d", low, high)
	}
}
