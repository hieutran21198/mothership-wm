package main

import "math"

// Live bass levels for the music zone. Panel monitors one playing music
// stream per Node at a low mono rate, only while Home shows the fleet, and
// reduces each hop to a few levels. Audio stays in memory and is never stored.
const (
	bassRate  = 8000
	bassHop   = 128 // samples per frame, about 62 frames/s
	bassBands = 16
)

// bassFrame holds 0..1 levels: Sub is 40–90 Hz, Kick is the strength of a
// kick that started in this frame (0 for none), and Bands run from 50 Hz up
// to 3.2 kHz.
type bassFrame struct {
	Sub, Kick float64
	Bands     [bassBands]float64
}

type biquad struct{ b0, b1, b2, a1, a2, z1, z2 float64 }

// bandpass is the RBJ cookbook band-pass with 0 dB peak gain.
func bandpass(f0, q float64) biquad {
	w := 2 * math.Pi * f0 / bassRate
	alpha := math.Sin(w) / (2 * q)
	a0 := 1 + alpha
	return biquad{b0: alpha / a0, b2: -alpha / a0, a1: -2 * math.Cos(w) / a0, a2: (1 - alpha) / a0}
}

func (f *biquad) step(x float64) float64 {
	y := f.b0*x + f.z1
	f.z1 = f.b1*x - f.a1*y + f.z2
	f.z2 = f.b2*x - f.a2*y
	return y
}

type bassAnalyzer struct {
	bands     [bassBands]biquad
	sub, low  biquad
	ref       float64 // loudest recent hop in dB; levels are relative to it
	avg       float64 // recent low-end power for kick onsets
	prev      float64 // low-end power of the previous hop
	sinceKick float64
}

func newBassAnalyzer() *bassAnalyzer {
	a := &bassAnalyzer{sub: bandpass(60, 1), low: bandpass(130, 1.2), ref: -60, sinceKick: 1}
	for i := range a.bands {
		a.bands[i] = bandpass(50*math.Pow(64, float64(i)/(bassBands-1)), 3)
	}
	return a
}

func decibels(sum float64, n int) float64 {
	return 10 * math.Log10(sum/float64(n)+1e-12)
}

// frame analyses one hop. Levels follow the track's own loudness, so a quiet
// player and a loud one move the zone alike.
func (a *bassAnalyzer) frame(x []float32) bassFrame {
	var out bassFrame
	if len(x) == 0 {
		return out
	}
	var all, sub, low float64
	var bands [bassBands]float64
	for _, s := range x {
		v := float64(s)
		all += v * v
		y := a.sub.step(v)
		sub += y * y
		y = a.low.step(v)
		low += y * y
		for i := range a.bands {
			y = a.bands[i].step(v)
			bands[i] += y * y
		}
	}
	dt := float64(len(x)) / bassRate
	loud := decibels(all, len(x))
	a.ref = math.Max(loud, math.Max(-60, a.ref-4*dt))
	a.sinceKick += dt
	if loud < -55 {
		a.avg, a.prev = 0, 0
		return out
	}
	level := func(sum float64) float64 {
		return math.Max(0, math.Min(1, (decibels(sum, len(x))-(a.ref-36))/30))
	}
	out.Sub = level(sub)
	for i := range bands {
		out.Bands[i] = level(bands[i])
	}
	// A kick is a sharp jump in low-end power over its recent average,
	// measured in linear power so a bass-heavy mix cannot saturate it.
	// Sustained bass raises the average but never jumps again.
	e := (.7*sub + .3*low) / float64(len(x))
	if a.avg > 0 && e > a.avg*2 && e > a.prev*1.4 && out.Sub > .3 && a.sinceKick > .17 {
		out.Kick = math.Max(.4, math.Min(1, .25+.25*math.Log2(e/a.avg)))
		a.sinceKick = 0
	}
	a.prev = e
	a.avg += (e - a.avg) * math.Min(1, dt*4)
	return out
}

// musicCaptureTargets picks one audible music stream per named Node: the
// lowest sink-input index, so the choice is stable between samples.
func musicCaptureTargets(routed []nodeAudioStream, isMusic func(audioStream) bool) map[string]uint32 {
	out := map[string]uint32{}
	for _, s := range routed {
		if s.stream.Corked || s.stream.Mute || s.node == "" || s.node == defaultAudioNode || !isMusic(s.stream) {
			continue
		}
		if index, ok := out[s.node]; !ok || s.stream.Index < index {
			out[s.node] = s.stream.Index
		}
	}
	return out
}
