package main

import (
	"math"
	"strconv"
)

// A level frame holds the spectrum bands, then the sub-bass level and the
// strength of a kick that started in that hop (0 for none).
const (
	mediaBands  = 24
	mediaSub    = mediaBands
	mediaKick   = mediaBands + 1
	mediaLevels = mediaBands + 2
)

// mediaStream selects an audible stream only when the player's process owns
// exactly one candidate. Shared browser audio is left unattributed.
func mediaStream(streams []audioStream, pid int, parent func(int) int) (audioKey, bool) {
	var selected audioKey
	found := false
	for _, stream := range streams {
		if stream.Corked || stream.Mute {
			continue
		}
		process, err := strconv.Atoi(stream.Properties["application.process.id"])
		if err != nil || !mediaProcessOwns(process, pid, parent) {
			continue
		}
		if found {
			return audioKey{}, false
		}
		selected, _ = streamKey(stream)
		found = true
	}
	return selected, found
}

func mediaProcessOwns(process, player int, parent func(int) int) bool {
	for depth := 0; depth < 32 && process > 1; depth++ {
		if process == player {
			return true
		}
		process = parent(process)
	}
	return false
}

type mediaAnalyzer struct {
	bands [mediaBands]biquad
	ref   float64
	// bass is the music zone's sub-bass and kick detector, so the tray
	// and the fleet pulse on the same beats.
	bass *bassAnalyzer
}

func newMediaAnalyzer() *mediaAnalyzer {
	a := &mediaAnalyzer{ref: -60, bass: newBassAnalyzer()}
	for i := range a.bands {
		a.bands[i] = bandpass(50*math.Pow(64, float64(i)/(mediaBands-1)), 3)
	}
	return a
}

func (a *mediaAnalyzer) frame(samples []float32) [mediaLevels]float64 {
	var out [mediaLevels]float64
	var energy [mediaBands]float64
	bass := a.bass.frame(samples)
	var sum float64
	for _, x := range samples {
		v := float64(x)
		sum += v * v
		for i := range a.bands {
			y := a.bands[i].step(v)
			energy[i] += y * y
		}
	}
	loud := decibels(sum, len(samples))
	if loud < -58 {
		return out
	}
	a.ref = math.Max(loud, math.Max(-60, a.ref-8*float64(len(samples))/bassRate))
	for i := range energy {
		out[i] = math.Max(0, math.Min(1, (decibels(energy[i], len(samples))-(a.ref-36))/36))
	}
	out[mediaSub], out[mediaKick] = bass.Sub, bass.Kick
	return out
}
