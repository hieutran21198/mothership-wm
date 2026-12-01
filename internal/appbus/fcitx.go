package appbus

import (
	"context"
	"errors"
	"fmt"
	"io"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"syscall"
	"time"
)

// FcitxRequested reports whether the user's environment selects Fcitx, as
// Fcitx's own setup does (XMODIFIERS=@im=fcitx or an fcitx IM module).
func FcitxRequested(env map[string]string) bool {
	if strings.Contains(env["XMODIFIERS"], "@im=fcitx") {
		return true
	}
	for _, key := range []string{"GTK_IM_MODULE", "QT_IM_MODULE", "SDL_IM_MODULE"} {
		if env[key] == "fcitx" {
			return true
		}
	}
	return false
}

// fcitxEnv is the daemon's environment: the child display and private bus,
// no parent display. A nested daemon reads a session-local configuration.
func fcitxEnv(env map[string]string, runtime, display, address, config string) []string {
	out := make([]string, 0, len(env)+6)
	for key, value := range env {
		switch key {
		case "DISPLAY", "WAYLAND_DISPLAY", "WAYLAND_SOCKET", "XDG_RUNTIME_DIR",
			"DBUS_SESSION_BUS_ADDRESS", "XDG_SESSION_TYPE", "XDG_CURRENT_DESKTOP", AddressEnv:
			continue
		case "XDG_CONFIG_HOME":
			if config != "" {
				continue
			}
		}
		out = append(out, key+"="+value)
	}
	out = append(out, "WAYLAND_DISPLAY="+display, "XDG_RUNTIME_DIR="+runtime,
		"DBUS_SESSION_BUS_ADDRESS="+address, "XDG_SESSION_TYPE=wayland",
		"XDG_CURRENT_DESKTOP=Mothership")
	if config != "" {
		out = append(out, "XDG_CONFIG_HOME="+config)
	}
	return out
}

// copyFcitxConfig copies the user's fcitx5 directory, following links, so a
// nested daemon never writes back to the parent desktop's profile.
func copyFcitxConfig(env map[string]string, dest string) error {
	base := env["XDG_CONFIG_HOME"]
	if base == "" && env["HOME"] != "" {
		base = filepath.Join(env["HOME"], ".config")
	}
	if err := os.MkdirAll(filepath.Join(dest, "fcitx5"), 0700); err != nil {
		return err
	}
	if base == "" {
		return nil
	}
	budget := int64(16 << 20)
	return copyTree(filepath.Join(base, "fcitx5"), filepath.Join(dest, "fcitx5"), &budget, 0)
}

func copyTree(src, dest string, budget *int64, depth int) error {
	entries, err := os.ReadDir(src)
	if errors.Is(err, os.ErrNotExist) {
		return nil
	}
	if err != nil || depth > 8 {
		return err
	}
	for _, entry := range entries {
		from, to := filepath.Join(src, entry.Name()), filepath.Join(dest, entry.Name())
		info, err := os.Stat(from)
		if err != nil {
			continue
		}
		switch {
		case info.IsDir():
			if err := os.MkdirAll(to, 0700); err != nil {
				return err
			}
			if err := copyTree(from, to, budget, depth+1); err != nil {
				return err
			}
		case info.Mode().IsRegular():
			if *budget -= info.Size(); *budget < 0 {
				return errors.New("Fcitx configuration exceeds 16 MiB")
			}
			data, err := os.ReadFile(from)
			if err != nil {
				return err
			}
			if err := os.WriteFile(to, data, 0600); err != nil {
				return err
			}
		}
	}
	return nil
}

// StartFcitx runs the installed Fcitx 5 on the child display and private
// application bus. It returns the daemon's PID, a stop function, and a
// channel that closes when the daemon exits. The caller authorizes the PID
// with the WM before Fcitx binds the input-method globals.
func StartFcitx(runtime, display, address string, env map[string]string, nested bool, stderr io.Writer) (int, func(), <-chan error, error) {
	if address == "" {
		return 0, nil, nil, errors.New("the private application bus is unavailable")
	}
	path, err := exec.LookPath("fcitx5")
	if err != nil {
		return 0, nil, nil, fmt.Errorf("fcitx5 is not installed: %w", err)
	}
	config := ""
	if nested {
		config = filepath.Join(runtime, "fcitx-config")
		if err := copyFcitxConfig(env, config); err != nil {
			return 0, nil, nil, fmt.Errorf("session configuration: %w", err)
		}
	}
	// Warnings and errors only; the daemon stays in the foreground.
	cmd := exec.Command(path, "--verbose=*=3")
	cmd.Env = fcitxEnv(env, runtime, display, address, config)
	cmd.Stdout, cmd.Stderr = stderr, stderr
	cmd.SysProcAttr = &syscall.SysProcAttr{Setpgid: true}
	if err := cmd.Start(); err != nil {
		return 0, nil, nil, err
	}
	done := make(chan error, 1)
	exited := make(chan struct{})
	go func() { done <- cmd.Wait(); close(exited) }()
	stop := func() {
		// Fcitx prints a crash-style report for any signal, so ask it to
		// exit over the bus first; signals are the fallback.
		ctx, cancel := context.WithTimeout(context.Background(), 2*time.Second)
		_ = exec.CommandContext(ctx, "gdbus", "call", "--address", address, "--timeout", "1",
			"--dest", "org.fcitx.Fcitx5", "--object-path", "/controller",
			"--method", "org.fcitx.Fcitx.Controller1.Exit").Run()
		cancel()
		select {
		case <-exited:
		case <-time.After(2 * time.Second):
			_ = cmd.Process.Signal(syscall.SIGTERM)
			select {
			case <-exited:
			case <-time.After(2 * time.Second):
				_ = syscall.Kill(-cmd.Process.Pid, syscall.SIGKILL)
				<-exited
			}
		}
		// Helpers Fcitx started stay in its process group.
		_ = syscall.Kill(-cmd.Process.Pid, syscall.SIGTERM)
	}
	return cmd.Process.Pid, stop, done, nil
}
