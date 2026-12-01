package main

import (
	"os"
	"path/filepath"
	"slices"
	"strings"
	"testing"

	"mothership-wm/internal/domainipc"
)

func TestHomeChatDefaultsToUserStateAndLocksTheProfile(t *testing.T) {
	state := t.TempDir()
	env := map[string]string{"XDG_STATE_HOME": state}
	want := domainipc.CoordinatorPreviewEnv + "=" + filepath.Join(state, "mothership-wm", "home-comms", homeChatJournal)
	got, release, err := prepareHomeChat(t.TempDir(), env)
	if err != nil {
		t.Fatal(err)
	}
	defer release()
	if !slices.Contains(got, want) || !slices.Contains(got, domainipc.CoordinatorProvidersEnv+"=1") {
		t.Fatalf("invalid default Home Chat environment: %v", got)
	}
	if _, _, err := prepareHomeChat(t.TempDir(), env); err == nil || !strings.Contains(err.Error(), "already open") {
		t.Fatalf("second launcher may write to the same profile: %v", err)
	}
	release()
	_, closeAnother, err := prepareHomeChat(t.TempDir(), env)
	if err != nil {
		t.Fatal(err)
	}
	closeAnother()
}

func TestHomeChatKeepsExistingProviderReview(t *testing.T) {
	home := t.TempDir()
	bin := filepath.Join(home, "repo", "bin")
	review := filepath.Join(bin, "command-center-providers")
	claude := filepath.Join(review, "config", "mothership", "claude-sdk")
	if err := os.MkdirAll(claude, 0700); err != nil {
		t.Fatal(err)
	}
	journal := filepath.Join(review, homeChatJournal)
	if err := os.WriteFile(journal, []byte("[]"), 0600); err != nil {
		t.Fatal(err)
	}
	candidate := filepath.Join(bin, "candidates", "build-A")
	got, release, err := prepareHomeChat(candidate, map[string]string{"HOME": home})
	if err != nil {
		t.Fatal(err)
	}
	defer release()
	if !slices.Contains(got, domainipc.CoordinatorPreviewEnv+"="+journal) ||
		!slices.Contains(got, claudeConfigEnv+"="+claude) {
		t.Fatalf("the older journal or native runtime profile was not reused: %v", got)
	}
	isolated := t.TempDir()
	got, closeIsolated, err := prepareHomeChat(candidate, map[string]string{"HOME": home, "XDG_STATE_HOME": isolated})
	if err != nil {
		t.Fatal(err)
	}
	defer closeIsolated()
	if slices.Contains(got, domainipc.CoordinatorPreviewEnv+"="+journal) {
		t.Fatalf("an isolated launcher adopted the review profile: %v", got)
	}
}

func TestHomeChatHonorsExplicitSimulation(t *testing.T) {
	journal := filepath.Join(t.TempDir(), "mock.json")
	got, release, err := prepareHomeChat(t.TempDir(), map[string]string{domainipc.CoordinatorPreviewEnv: journal})
	if err != nil {
		t.Fatal(err)
	}
	defer release()
	if !slices.Contains(got, domainipc.CoordinatorPreviewEnv+"="+journal) ||
		!slices.Contains(got, domainipc.CoordinatorProvidersEnv+"=") {
		t.Fatalf("explicit simulation was changed: %v", got)
	}
}
