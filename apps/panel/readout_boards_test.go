//go:build linux

package main

import (
	"testing"
	"time"
)

func TestReadoutHistoryFillsFromTheRightAndKeepsSixty(t *testing.T) {
	var h readoutHistory
	cpu, ram := h.series()
	if cpu[59] != -1 || ram[0] != -1 {
		t.Fatalf("empty history must be all gaps: %v %v", cpu[59], ram[0])
	}
	h.push(-1, 0, 0) // warming counters
	h.push(30, 4, 16)
	cpu, ram = h.series()
	if cpu[57] != -1 || cpu[58] != -1 || cpu[59] != 30 || ram[58] != -1 || ram[59] != 25 {
		t.Fatalf("new samples must fill from the right with gaps: cpu %v ram %v", cpu[56:], ram[56:])
	}
	for i := 0; i < 70; i++ {
		h.push(i, float64(i)/10, 10)
	}
	cpu, ram = h.series()
	if cpu[0] != 10 || cpu[59] != 69 || ram[59] != 69 {
		t.Fatalf("ring must keep the last 60 oldest first: first %v last %v ram %v", cpu[0], cpu[59], ram[59])
	}
	h.push(150, 12, 10)
	cpu, ram = h.series()
	if cpu[59] != 100 || ram[59] != 100 {
		t.Fatalf("readings are capped at 100%%: %v %v", cpu[59], ram[59])
	}
}

func TestReadoutHistorySummary(t *testing.T) {
	var h readoutHistory
	cpu, ram := h.summary()
	if cpu != "Now — · Peak — · Avg —" || ram != "Now — · Peak —" {
		t.Fatalf("empty summary: %q %q", cpu, ram)
	}
	h.push(10, 7.6, 16)
	h.push(48, 8.1, 16)
	h.push(-1, 0, 0)
	h.push(12, 7.8, 16)
	cpu, ram = h.summary()
	if cpu != "Now 12% · Peak 48% · Avg 23%" {
		t.Fatalf("cpu summary %q", cpu)
	}
	if ram != "Now 7.8 GiB · Peak 8.1 GiB" {
		t.Fatalf("ram summary %q", ram)
	}
	h.push(-1, 0, 0)
	cpu, ram = h.summary()
	if cpu != "Now — · Peak 48% · Avg 23%" || ram != "Now — · Peak 8.1 GiB" {
		t.Fatalf("a missing sample is a dash: %q %q", cpu, ram)
	}
}

func TestCalendarPageStartsMondayAndMarksToday(t *testing.T) {
	today := time.Date(2026, time.November, 30, 14, 5, 0, 0, time.Local)
	page := calendarPage(today, 0)
	if page.title != "November 2026" {
		t.Fatalf("title %q", page.title)
	}
	// 1 November 2026 is a Sunday: the first row is 26–31 October, then 1.
	want := []int{-26, -27, -28, -29, -30, -31, 1, 2, 3, 4, 5, 6, 7, 8}
	cells := page.cells()
	for i, d := range want {
		if cells[i] != d {
			t.Fatalf("cell %d = %d, want %d (%v)", i, cells[i], d, cells[:14])
		}
	}
	if page.today != 35 || cells[35] != 30 || cells[36] != -1 || cells[41] != -6 {
		t.Fatalf("today at %d, tail %v", page.today, cells[35:])
	}
	if got := readoutDay(today); got != "Monday 30 November" {
		t.Fatalf("day %q", got)
	}
}

func TestCalendarPageStepsAcrossYears(t *testing.T) {
	today := time.Date(2026, time.November, 30, 9, 0, 0, 0, time.Local)
	for _, tc := range []struct {
		offset int
		title  string
		first  int // first cell
		lead   int // cells from the previous month
	}{
		{2, "January 2027", -28, 4},   // 1 January 2027 is a Friday
		{-1, "October 2026", -28, 3},  // 1 October 2026 is a Thursday
		{-11, "December 2025", 1, 0},  // 1 December 2025 is a Monday
		{3, "February 2027", 1, 0},    // 1 February 2027 is a Monday
		{-9, "February 2026", -26, 6}, // 1 February 2026 is a Sunday
	} {
		page := calendarPage(today, tc.offset)
		cells := page.cells()
		if page.title != tc.title || cells[0] != tc.first || page.today != -1 {
			t.Fatalf("offset %d: %q first %d today %d", tc.offset, page.title, cells[0], page.today)
		}
		if cells[tc.lead] != 1 || (tc.lead > 0 && cells[tc.lead-1] >= 0) {
			t.Fatalf("offset %d: day 1 should follow %d adjacent days: %v", tc.offset, tc.lead, cells[:8])
		}
	}
}
