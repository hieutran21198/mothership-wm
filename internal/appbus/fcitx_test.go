package appbus

import (
	"io"
	"os"
	"path/filepath"
	"slices"
	"testing"
)

func TestFcitxRequested(t *testing.T) {
	for _, env := range []map[string]string{
		{"XMODIFIERS": "@im=fcitx"}, {"GTK_IM_MODULE": "fcitx"}, {"QT_IM_MODULE": "fcitx"},
	} {
		if !FcitxRequested(env) {
			t.Errorf("%v should select Fcitx", env)
		}
	}
	for _, env := range []map[string]string{{}, {"XMODIFIERS": "@im=ibus"}, {"GTK_IM_MODULE": "wayland"}} {
		if FcitxRequested(env) {
			t.Errorf("%v should not select Fcitx", env)
		}
	}
}

func TestFcitxEnvUsesSessionDisplayAndBus(t *testing.T) {
	env := map[string]string{"DISPLAY": ":0", "WAYLAND_DISPLAY": "wayland-1", "HOME": "/home/u",
		"DBUS_SESSION_BUS_ADDRESS": "unix:path=/parent", "XDG_CONFIG_HOME": "/home/u/.config"}
	got := fcitxEnv(env, "/run/m", "/run/m/wayland-2", "unix:path=/run/m/bus", "/run/m/fcitx-config")
	for _, want := range []string{"HOME=/home/u", "WAYLAND_DISPLAY=/run/m/wayland-2", "XDG_RUNTIME_DIR=/run/m",
		"DBUS_SESSION_BUS_ADDRESS=unix:path=/run/m/bus", "XDG_CONFIG_HOME=/run/m/fcitx-config"} {
		if !slices.Contains(got, want) {
			t.Errorf("missing %s in %v", want, got)
		}
	}
	for _, gone := range []string{"DISPLAY=:0", "WAYLAND_DISPLAY=wayland-1", "XDG_CONFIG_HOME=/home/u/.config"} {
		if slices.Contains(got, gone) {
			t.Errorf("kept %s", gone)
		}
	}
	// A native daemon keeps the user's configuration.
	if native := fcitxEnv(env, "/run/m", "/run/m/wayland-2", "unix:path=/run/m/bus", ""); !slices.Contains(native, "XDG_CONFIG_HOME=/home/u/.config") {
		t.Errorf("native daemon lost XDG_CONFIG_HOME: %v", native)
	}
}

func TestCopyFcitxConfig(t *testing.T) {
	home := t.TempDir()
	src := filepath.Join(home, ".config", "fcitx5")
	if err := os.MkdirAll(filepath.Join(src, "conf"), 0700); err != nil {
		t.Fatal(err)
	}
	store := filepath.Join(home, "store-profile")
	if err := os.WriteFile(store, []byte("[Groups/0]\n"), 0444); err != nil {
		t.Fatal(err)
	}
	// Managed setups link files from a read-only store.
	if err := os.Symlink(store, filepath.Join(src, "profile")); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(filepath.Join(src, "conf", "lotus.conf"), []byte("a=1\n"), 0600); err != nil {
		t.Fatal(err)
	}
	dest := filepath.Join(t.TempDir(), "fcitx-config")
	if err := copyFcitxConfig(map[string]string{"HOME": home}, dest); err != nil {
		t.Fatal(err)
	}
	profile := filepath.Join(dest, "fcitx5", "profile")
	info, err := os.Lstat(profile)
	if err != nil || !info.Mode().IsRegular() || info.Mode().Perm() != 0600 {
		t.Fatalf("profile copy: %v %v", info, err)
	}
	if data, _ := os.ReadFile(filepath.Join(dest, "fcitx5", "conf", "lotus.conf")); string(data) != "a=1\n" {
		t.Fatalf("addon config copy: %q", data)
	}
	// Without a user configuration the daemon starts from its defaults.
	empty := filepath.Join(t.TempDir(), "fcitx-config")
	if err := copyFcitxConfig(map[string]string{"HOME": t.TempDir()}, empty); err != nil {
		t.Fatal(err)
	}
	if _, err := os.Stat(filepath.Join(empty, "fcitx5")); err != nil {
		t.Fatal(err)
	}
}

func TestStartFcitxReportsMissingDaemonOrBus(t *testing.T) {
	if _, _, _, err := StartFcitx(t.TempDir(), "wayland-1", "", nil, true, io.Discard); err == nil {
		t.Fatal("started without the application bus")
	}
	t.Setenv("PATH", t.TempDir())
	if _, _, _, err := StartFcitx(t.TempDir(), "wayland-1", "unix:path=/nonexistent", nil, true, io.Discard); err == nil {
		t.Fatal("started without an fcitx5 executable")
	}
}
