package main

import (
	"os"
	"path/filepath"
	"slices"
	"strings"
	"testing"
	"time"
	"unicode/utf8"

	"mothership-wm/internal/domainipc"
)

func TestNotificationApprovalRejectsReplacedAndOfflineRequests(t *testing.T) {
	r := domainipc.AgentRequest{ID: 42, Agent: "codex-1", Kind: domainipc.RequestApproval,
		State: domainipc.RequestOpen, Command: "nodes connect Dev", Created: 100}
	a := notificationApproval{request: r, generation: 2}
	s := domainipc.Snapshot{Requests: []domainipc.AgentRequest{r}}
	if !a.available(s, 2) {
		t.Fatal("the displayed request must be actionable")
	}
	if a.available(s, 3) || a.available(domainipc.Snapshot{}, 2) {
		t.Fatal("a reconnect or disconnect must invalidate the displayed request")
	}
	s.Requests[0].ID++
	if a.available(s, 2) {
		t.Fatal("the replacement must get its own decision")
	}
	s.Requests[0] = r
	s.Requests[0].State = domainipc.RequestExpired
	if a.available(s, 2) {
		t.Fatal("an expired request must not be actionable")
	}
}

func TestNotificationLogKeepsPendingApprovalsWhenCleared(t *testing.T) {
	a := &notificationApproval{status: "Approval needed"}
	l := notificationLog{entries: []notification{{id: 1, Source: "Dev", approval: a}, {id: 2, Source: "Dev"}}}
	if err := l.deleteEntry(1); err != nil {
		t.Fatal(err)
	}
	if err := l.clear(""); err != nil || len(l.entries) != 1 || l.entries[0].id != 1 {
		t.Fatalf("clear removed the pending approval: %+v, %v", l.entries, err)
	}
	a.status = "Denied"
	if err := l.clear(""); err != nil || len(l.entries) != 0 {
		t.Fatalf("clear kept a settled approval: %+v, %v", l.entries, err)
	}
}

func TestNotificationOriginUsesOnlyUnambiguousLiveNodeAndWindow(t *testing.T) {
	state := domainipc.Snapshot{WMReady: true, Session: "test-session", Selection: domainipc.Selection{Domain: "Review"}, Windows: []domainipc.Window{
		{ID: 1, PID: 42, Domain: "Dev", Mapped: true},
		{ID: 2, PID: 42, Domain: "Dev", Mapped: true},
		{ID: 3, PID: 42, Domain: "Review", Mapped: false},
		{ID: 4, PID: 72, Mapped: true},
	}}
	empty := domainipc.WindowRef{}
	if source, window := notificationOrigin(state, 42); source != "Dev" || window != empty {
		t.Fatal(source, window)
	}
	want := domainipc.WindowRef{Session: state.Session, WindowID: 4}
	if source, window := notificationOrigin(state, 72); source != noticeDefault || window != want {
		t.Fatal(source, window)
	}
	for _, p := range []int{0, 99} {
		if source, window := notificationOrigin(state, p); source != noticeVoid || window != empty {
			t.Fatal(source, window)
		}
	}
	state.Windows[2].Mapped = true
	if source, window := notificationOrigin(state, 42); source != noticeVoid || window != empty {
		t.Fatal(source, window)
	}
	state.Windows[1].Mapped, state.Windows[2].Mapped = false, false
	want.WindowID = 1
	if source, window := notificationOrigin(state, 42); source != "Dev" || window != want {
		t.Fatal(source, window)
	}
	state.WMReady = false
	if source, window := notificationOrigin(state, 72); source != noticeVoid || window != empty {
		t.Fatal(source, window)
	}
}

func TestNoticeAttentionMarksOnlyOneResolvedWindow(t *testing.T) {
	state := domainipc.Snapshot{WMReady: true, Session: "test-session", Windows: []domainipc.Window{
		{ID: 1, PID: 42, Domain: "Ops", Mapped: true},
		{ID: 2, PID: 42, Domain: "Ops", Mapped: true},
		{ID: 5, PID: 51, Domain: "Ops", Mapped: true},
		{ID: 6, PID: 61, Mapped: true},
	}}
	for _, c := range []struct {
		pid  int
		want uint64
	}{
		{51, 5}, // A single-window app marks its window.
		{61, 6}, // So does a Default Node window.
		{42, 0}, // Two windows: ambiguous.
		{99, 0}, // Unresolvable sender: From the Void.
	} {
		source, window := notificationOrigin(state, c.pid)
		if got := noticeAttentionWindow(source, window); got != c.want {
			t.Errorf("pid %d: got %d, want %d", c.pid, got, c.want)
		}
	}
	// Mothership notices carry an explicit source and never a window.
	if got := noticeAttentionWindow(noticeHome, domainipc.WindowRef{Session: "test-session", WindowID: 5}); got != 0 {
		t.Fatal(got)
	}
	if got := noticeAttentionWindow("Ops", domainipc.WindowRef{}); got != 0 {
		t.Fatal(got)
	}
}

func TestToastRouting(t *testing.T) {
	for _, c := range []struct {
		mode          int
		source, shown string
		want          bool
	}{
		{toastCurrent, "Dev", "Dev", true},
		{toastCurrent, "Dev", "Review", false},
		{toastCurrent, "Dev", noticeHome, false},
		{toastCurrent, noticeHome, noticeHome, true},
		{toastCurrent, noticeVoid, noticeHome, false},
		{toastAll, "Dev", "Review", true},
		{toastAll, noticeVoid, "Dev", true},
		{toastOff, "Dev", "Dev", false},
		{toastOff, noticeHome, noticeHome, false},
	} {
		if got := showToast(c.mode, c.source, c.shown); got != c.want {
			t.Fatalf("%+v got %v", c, got)
		}
	}
}

func TestNotificationAppGroupsFollowNewestEntry(t *testing.T) {
	entries := []notification{
		{App: "Brave", id: 5},
		{App: "System", id: 4},
		{App: "Brave", id: 3},
		{id: 2},
		{App: "App", id: 1},
	}
	groups := groupNotificationApps(entries)
	names := make([]string, 0, len(groups))
	var order []uint32
	for _, group := range groups {
		names = append(names, group.name)
		for _, entry := range group.entries {
			order = append(order, entry.id)
		}
	}
	if !slices.Equal(names, []string{"Brave", "System", "App"}) || !slices.Equal(order, []uint32{5, 3, 4, 2, 1}) {
		t.Fatalf("groups %v, entry order %v", names, order)
	}
}

func TestNotificationHistoryPersistsSourceAndReadState(t *testing.T) {
	t.Setenv("XDG_STATE_HOME", t.TempDir())
	l := openNotificationLog()
	l.prepend(notification{Source: noticeHome, App: "System", Title: "Reloaded", Received: time.Now()})
	first := domainipc.WindowRef{Session: "first-session", WindowID: 1}
	other := domainipc.WindowRef{Session: "second-session", WindowID: 2}
	l.prepend(notification{Source: "Dev", App: "Terminal", Title: "Running", BusID: 2, Received: time.Now(), window: first})
	id := l.entries[0].id
	l.prepend(notification{Source: "Review", App: "Terminal", Title: "Complete", BusID: 2, Received: time.Now(), window: other})
	if got := l.entries[0]; got.id != id || got.window != first {
		t.Fatalf("replacement changed the original entry or window: %+v", got)
	}
	l.markRead("")
	l = openNotificationLog()
	if len(l.entries) != 2 || l.entries[0].Source != "Dev" || l.entries[0].Title != "Complete" ||
		l.entries[0].BusID != 0 || l.entries[0].window.WindowID != 0 || !l.entries[0].Read || !l.entries[1].Read {
		t.Fatalf("%+v", l.entries)
	}
	st, err := os.Stat(l.path)
	if err != nil || st.Mode().Perm() != 0600 {
		t.Fatalf("private log: %v %v", st, err)
	}
	if s := noticeText(strings.Repeat("ầ", 300), 200); len(s) > 200 || !utf8.ValidString(s) {
		t.Fatalf("invalid bounded text: %d", len(s))
	}
}

func TestToastModeSavesWithHomeOptions(t *testing.T) {
	path := filepath.Join(t.TempDir(), "config.json")
	if err := os.WriteFile(path, []byte(`{"home_panel":{"other":true}}`), 0600); err != nil {
		t.Fatal(err)
	}
	p := loadPanelPreferences(panelConfigPaths{user: path}, strictPreferenceWarnings(t))
	if p.toastMode != toastCurrent {
		t.Fatal(p.toastMode)
	}
	mode := toastOff
	if err := p.saveHomePreferences(path, nil, nil, &mode, nil, nil, nil); err != nil {
		t.Fatal(err)
	}
	if got := loadPanelPreferences(panelConfigPaths{user: path}, strictPreferenceWarnings(t)).toastMode; got != toastOff {
		t.Fatal(got)
	}
	raw, _ := os.ReadFile(path)
	if !strings.Contains(string(raw), `"other": true`) {
		t.Fatal(string(raw))
	}
}

func TestClearNotificationLogScopeAndPersistence(t *testing.T) {
	t.Setenv("XDG_STATE_HOME", t.TempDir())
	l := openNotificationLog()
	for _, source := range []string{"Dev", noticeHome, noticeVoid, "Dev"} {
		l.prepend(notification{Source: source, Title: source})
	}
	if err := l.clear("Dev"); err != nil {
		t.Fatal(err)
	}
	l = openNotificationLog()
	if len(l.entries) != 2 || l.entries[0].Source != noticeVoid || l.entries[1].Source != noticeHome {
		t.Fatalf("scoped clear retained wrong records: %+v", l.entries)
	}
	if err := l.clear(""); err != nil {
		t.Fatal(err)
	}
	if got := openNotificationLog(); len(got.entries) != 0 {
		t.Fatalf("cleared entries returned: %+v", got.entries)
	}
}

func TestClearNotificationLogKeepsRecordsOnWriteFailure(t *testing.T) {
	l := notificationLog{path: t.TempDir(), entries: []notification{{Source: noticeHome, Title: "Keep"}}}
	if err := l.clear(""); err == nil || len(l.entries) != 1 {
		t.Fatalf("clear must report failure and keep history: %v, %+v", err, l.entries)
	}
}

func TestNotificationRecordActionsSurviveReplacementAndReload(t *testing.T) {
	t.Setenv("XDG_STATE_HOME", t.TempDir())
	l := openNotificationLog()
	l.prepend(notification{Source: "Dev", Title: "Same title", BusID: 1})
	id := l.entries[0].id
	l.prepend(notification{Source: "Review", Title: "Same title"})
	l.prepend(notification{Source: "Review", Title: "Same title", BusID: 1})
	if l.entries[0].id != id || l.entries[0].Source != "Dev" || !l.markEntryRead(id) {
		t.Fatalf("replacement lost its identity or could not be marked read: %+v", l.entries)
	}
	if !l.entries[0].Read || l.entries[1].Read || l.markEntryRead(id) {
		t.Fatalf("read changed the wrong records: %+v", l.entries)
	}
	l = openNotificationLog()
	if len(l.entries) != 2 || l.entries[0].id == 0 || l.entries[0].id == l.entries[1].id || !l.entries[0].Read {
		t.Fatalf("reload lost distinct records or their read state: %+v", l.entries)
	}
	if err := l.deleteEntry(l.entries[0].id); err != nil {
		t.Fatal(err)
	}
	l = openNotificationLog()
	if len(l.entries) != 1 || l.entries[0].Source != "Review" || l.entries[0].Read {
		t.Fatalf("delete changed the wrong records: %+v", l.entries)
	}
	l.path = t.TempDir()
	if err := l.deleteEntry(l.entries[0].id); err == nil || len(l.entries) != 1 {
		t.Fatalf("failed delete changed history: %v %+v", err, l.entries)
	}
}
