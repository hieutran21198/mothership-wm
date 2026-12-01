package main

import (
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"strings"
	"syscall"

	"mothership-wm/internal/domainipc"
)

const (
	homeChatProfileEnv = "MOTHERSHIP_COORDINATOR_PROFILE"
	claudeConfigEnv    = "MOTHERSHIP_CLAUDE_CONFIG_DIR"
	homeChatJournal    = "provider-events.json"
)

// Home Chat follows the user profile across candidate changes. An explicit
// journal lets isolated tests choose their own state and provider mode.
func prepareHomeChat(bin string, original map[string]string) ([]string, func(), error) {
	journal, mode := original[domainipc.CoordinatorPreviewEnv], original[domainipc.CoordinatorProvidersEnv]
	if journal == "" {
		profile, err := homeChatProfile(bin, original)
		if err != nil {
			return nil, nil, err
		}
		journal, mode = filepath.Join(profile, homeChatJournal), "1"
	}
	if !filepath.IsAbs(journal) {
		return nil, nil, errors.New("the chat journal path must be absolute")
	}
	profile := filepath.Dir(journal)
	if err := os.MkdirAll(profile, 0700); err != nil {
		return nil, nil, fmt.Errorf("create chat profile: %w", err)
	}
	// Use the same profile lock as the original review launcher. Keep it
	// separate from the journal, which desktopd replaces atomically.
	lock, err := os.OpenFile(filepath.Join(profile, ".coordinator-review.lock"), os.O_CREATE|os.O_RDWR, 0600)
	if err != nil {
		return nil, nil, fmt.Errorf("open chat profile lock: %w", err)
	}
	if err := syscall.Flock(int(lock.Fd()), syscall.LOCK_EX|syscall.LOCK_NB); err != nil {
		lock.Close()
		if errors.Is(err, syscall.EWOULDBLOCK) {
			return nil, nil, errors.New("the chat profile is already open in another session")
		}
		return nil, nil, fmt.Errorf("lock chat profile: %w", err)
	}
	env := []string{
		domainipc.CoordinatorPreviewEnv + "=" + journal,
		domainipc.CoordinatorProvidersEnv + "=" + mode,
	}
	// Keep Claude's native session store with the journal by default. This is
	// also the location used by the original isolated review profile.
	if mode == "1" && original[claudeConfigEnv] == "" {
		env = append(env, claudeConfigEnv+"="+filepath.Join(profile, "config", "mothership", "claude-sdk"))
	}
	return env, func() { _ = lock.Close() }, nil
}

func homeChatProfile(bin string, original map[string]string) (string, error) {
	if profile := original[homeChatProfileEnv]; profile != "" {
		if !filepath.IsAbs(profile) {
			return "", errors.New("the chat profile path must be absolute")
		}
		return filepath.Clean(profile), nil
	}
	home := original["HOME"]
	state := original["XDG_STATE_HOME"]
	useDefaultState := !filepath.IsAbs(state) || filepath.Clean(state) == filepath.Join(home, ".local", "state")
	if !filepath.IsAbs(state) {
		if !filepath.IsAbs(home) {
			return "", errors.New("Home Chat needs an absolute XDG_STATE_HOME or HOME")
		}
		state = filepath.Join(home, ".local", "state")
	}
	profile := filepath.Join(state, "mothership-wm", "home-comms")
	if useDefaultState {
		if _, err := os.Lstat(filepath.Join(profile, homeChatJournal)); errors.Is(err, os.ErrNotExist) {
			if review := previousHomeChatProfile(bin, home); review != "" {
				return review, nil
			}
		}
	}
	return profile, nil
}

func previousHomeChatProfile(bin, home string) string {
	if filepath.Base(filepath.Dir(bin)) == "candidates" {
		bin = filepath.Dir(filepath.Dir(bin))
	}
	if filepath.Base(bin) != "bin" || !filepath.IsAbs(home) {
		return ""
	}
	dir := filepath.Join(bin, "command-center-providers")
	rel, err := filepath.Rel(home, dir)
	if err != nil || rel == ".." || strings.HasPrefix(rel, "../") {
		return ""
	}
	info, err := os.Lstat(filepath.Join(dir, homeChatJournal))
	if err == nil && info.Mode().IsRegular() {
		return dir
	}
	return ""
}
