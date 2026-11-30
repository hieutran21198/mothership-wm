//go:build linux

package main

import (
	"fmt"
	"time"
)

// readoutHistoryLen is the Load board span: one sample per second.
const readoutHistoryLen = 60

type readoutPoint struct {
	cpu         int     // whole-host busy %, -1 when missing or warming
	used, total float64 // GiB; total <= 0 when missing
}

// readoutHistory keeps the last 60 one-second CPU and RAM samples for the
// Panel session. It lives in memory only and never changes the sampler.
type readoutHistory struct {
	points [readoutHistoryLen]readoutPoint
	next   int
	count  int
}

func (h *readoutHistory) push(cpu int, used, total float64) {
	if cpu > 100 {
		cpu = 100
	}
	h.points[h.next] = readoutPoint{cpu: cpu, used: used, total: total}
	h.next = (h.next + 1) % readoutHistoryLen
	if h.count < readoutHistoryLen {
		h.count++
	}
}

// series returns CPU and RAM percent, oldest first. Slots before the
// first sample are gaps (-1), so a new session fills from the right.
func (h *readoutHistory) series() (cpu, ram [readoutHistoryLen]float64) {
	for i := range cpu {
		cpu[i], ram[i] = -1, -1
	}
	for i := 0; i < h.count; i++ {
		p := h.points[(h.next-h.count+i+readoutHistoryLen)%readoutHistoryLen]
		slot := readoutHistoryLen - h.count + i
		if p.cpu >= 0 {
			cpu[slot] = float64(p.cpu)
		}
		if p.total > 0 {
			ram[slot] = min(100, 100*p.used/p.total)
		}
	}
	return cpu, ram
}

func (h *readoutHistory) last() (readoutPoint, bool) {
	if h.count == 0 {
		return readoutPoint{}, false
	}
	return h.points[(h.next+readoutHistoryLen-1)%readoutHistoryLen], true
}

// summary states the strips as text: "Now 12% · Peak 48% · Avg 20%" and
// "Now 7.8 GiB · Peak 8.1 GiB". A missing value is a dash.
func (h *readoutHistory) summary() (cpu, ram string) {
	peakCPU, sumCPU, nCPU := -1, 0, 0
	peakRAM, nRAM := 0.0, 0
	for i := 0; i < h.count; i++ {
		p := h.points[(h.next-h.count+i+readoutHistoryLen)%readoutHistoryLen]
		if p.cpu >= 0 {
			peakCPU = max(peakCPU, p.cpu)
			sumCPU += p.cpu
			nCPU++
		}
		if p.total > 0 {
			peakRAM = max(peakRAM, p.used)
			nRAM++
		}
	}
	nowCPU, nowRAM := "—", "—"
	if p, ok := h.last(); ok {
		if p.cpu >= 0 {
			nowCPU = fmt.Sprintf("%d%%", p.cpu)
		}
		if p.total > 0 {
			nowRAM = fmt.Sprintf("%.1f GiB", p.used)
		}
	}
	peak, avg, ramPeak := "—", "—", "—"
	if nCPU > 0 {
		peak = fmt.Sprintf("%d%%", peakCPU)
		avg = fmt.Sprintf("%d%%", (sumCPU+nCPU/2)/nCPU)
	}
	if nRAM > 0 {
		ramPeak = fmt.Sprintf("%.1f GiB", peakRAM)
	}
	return "Now " + nowCPU + " · Peak " + peak + " · Avg " + avg, "Now " + nowRAM + " · Peak " + ramPeak
}

// readoutDay is the clock opener's reading: "Monday 30 November".
func readoutDay(now time.Time) string {
	return now.Format("Monday 2 January")
}

// calendarMonth is one read-only month page, Monday first, six weeks.
type calendarMonth struct {
	title string // "November 2026"
	days  [42]int
	// inMonth marks days of the shown month; the rest are adjacent months.
	inMonth [42]bool
	today   int // cell index of today, -1 when another month is shown
}

// calendarPage returns the month offset months from today's month.
func calendarPage(today time.Time, offset int) calendarMonth {
	y, m, d := today.Date()
	first := time.Date(y, m+time.Month(offset), 1, 12, 0, 0, 0, today.Location())
	lead := (int(first.Weekday()) + 6) % 7 // Monday is column 0
	start := first.AddDate(0, 0, -lead)
	page := calendarMonth{title: first.Format("January 2006"), today: -1}
	for i := range page.days {
		day := start.AddDate(0, 0, i)
		page.days[i] = day.Day()
		page.inMonth[i] = day.Month() == first.Month()
		if day.Year() == y && day.Month() == m && day.Day() == d {
			page.today = i
		}
	}
	return page
}

// calendarCells encodes a page for C: positive days belong to the month,
// negative days to the adjacent months.
func (c calendarMonth) cells() [42]int {
	var out [42]int
	for i, d := range c.days {
		out[i] = d
		if !c.inMonth[i] {
			out[i] = -d
		}
	}
	return out
}
