package appbus

import (
	"context"
	"fmt"
	"io"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"time"
)

const (
	gtkPortalConfig = "[preferred]\ndefault=none\norg.freedesktop.impl.portal.FileChooser=gtk\norg.freedesktop.impl.portal.Settings=gtk\n"
	gtkPortal       = "[portal]\nDBusName=org.freedesktop.impl.portal.desktop.gtk\nInterfaces=org.freedesktop.impl.portal.FileChooser;org.freedesktop.impl.portal.Settings;\n"
	castPortal      = "[portal]\nDBusName=org.freedesktop.impl.portal.desktop.wlr\nInterfaces=org.freedesktop.impl.portal.ScreenCast;\n"
	castBackendName = "org.freedesktop.impl.portal.desktop.wlr"
	// XDPWEnv points at xdg-desktop-portal-wlr when it is not on XDG_DATA_DIRS.
	XDPWEnv = "MOTHERSHIP_XDPW"
)

// Resolve one installed entry without importing host service directories.
func installedService(env map[string]string, name string) string {
	dirs := env["XDG_DATA_DIRS"]
	if dirs == "" {
		dirs = "/usr/local/share:/usr/share"
	}
	for _, dir := range filepath.SplitList(dirs) {
		if !filepath.IsAbs(dir) {
			continue
		}
		data, err := os.ReadFile(filepath.Join(dir, "dbus-1", "services", name+".service"))
		if err != nil {
			continue
		}
		for _, line := range strings.Split(string(data), "\n") {
			path, ok := strings.CutPrefix(line, "Exec=")
			if !ok || !filepath.IsAbs(path) {
				continue
			}
			if info, err := os.Stat(path); err == nil &&
				info.Mode().IsRegular() && info.Mode().Perm()&0111 != 0 {
				return path
			}
		}
	}
	return ""
}

// castBackend finds xdg-desktop-portal-wlr: an explicit path, then the
// installed D-Bus service.
func castBackend(env map[string]string) string {
	path := env[XDPWEnv]
	if path == "" {
		path = os.Getenv(XDPWEnv)
	}
	if path != "" && filepath.IsAbs(path) {
		if info, err := os.Stat(path); err == nil && info.Mode().IsRegular() && info.Mode().Perm()&0111 != 0 {
			return path
		}
	}
	return installedService(env, castBackendName)
}

// castConfig is the backend's configuration: the Mothership chooser and a
// frame cap. chooser is already a shell command line.
func castConfig(chooser string) string {
	return "[screencast]\nchooser_type=dmenu\nchooser_cmd=" + chooser + "\nmax_fps=60\n"
}

// ShellQuote quotes one argument for /bin/sh.
func ShellQuote(s string) string {
	return "'" + strings.ReplaceAll(s, "'", `'\''`) + "'"
}

// StartGTKPortal runs the file chooser and settings on the private bus
// and the child display. The launcher owns their lifetime.
func StartGTKPortal(ctx context.Context, runtime, display, address string, env map[string]string, stderr io.Writer) (func(), error) {
	stop, _, err := StartPortals(ctx, runtime, display, address, env, "", nil, stderr)
	return stop, err
}

// StartPortals also runs the ScreenCast backend when chooser is set and the
// backend is installed. castPID is its process, which alone may bind the
// WM's capture globals; 0 means Transmit is unavailable. A missing or
// failing backend never stops the other portals.
//
// The backend reads the compositor's globals as soon as it connects, so
// it waits in a shell that keeps its PID until announce has named that
// PID to the WM and a Wayland round trip proves the WM has read it.
func StartPortals(ctx context.Context, runtime, display, address string, env map[string]string, chooser string,
	announce func(pid int) error, stderr io.Writer) (stop func(), castPID int, err error) {
	const frontendName = "org.freedesktop.portal.Desktop"
	const backendName = "org.freedesktop.impl.portal.desktop.gtk"
	portal := installedService(env, frontendName)
	backend := installedService(env, backendName)
	if portal == "" || backend == "" {
		return nil, 0, fmt.Errorf("xdg-desktop-portal and xdg-desktop-portal-gtk are required")
	}
	configDir := filepath.Join(runtime, "portal-config")
	if err := os.MkdirAll(configDir, 0700); err != nil {
		return nil, 0, err
	}
	xdpw := ""
	if chooser != "" {
		if xdpw = castBackend(env); xdpw == "" {
			fmt.Fprintln(stderr, "mothership: Transmit unavailable: xdg-desktop-portal-wlr is not installed")
		}
	}
	preferred := gtkPortalConfig
	if xdpw != "" {
		preferred += "org.freedesktop.impl.portal.ScreenCast=wlr\n"
		if err := os.WriteFile(filepath.Join(configDir, "wlr.portal"), []byte(castPortal), 0600); err != nil {
			return nil, 0, err
		}
		if err := os.WriteFile(filepath.Join(configDir, "xdpw.conf"), []byte(castConfig(chooser)), 0600); err != nil {
			return nil, 0, err
		}
	}
	if err := os.WriteFile(filepath.Join(configDir, "mothership-portals.conf"), []byte(preferred), 0600); err != nil {
		return nil, 0, err
	}
	if err := os.WriteFile(filepath.Join(configDir, "gtk.portal"), []byte(gtkPortal), 0600); err != nil {
		return nil, 0, err
	}
	// Portals reach the user's PipeWire in the real runtime dir, as apps do:
	// the frontend's OpenPipeWireRemote and the ScreenCast backend both need it.
	pipewire := env["PIPEWIRE_RUNTIME_DIR"]
	if pipewire == "" {
		pipewire = env["XDG_RUNTIME_DIR"]
	}
	if pipewire == "" {
		pipewire = fmt.Sprintf("/run/user/%d", os.Getuid())
	}
	setEnv := func(cmd *exec.Cmd) {
		for key, value := range env {
			if key != "DISPLAY" && key != "WAYLAND_SOCKET" {
				cmd.Env = append(cmd.Env, key+"="+value)
			}
		}
		cmd.Env = append(cmd.Env, "WAYLAND_DISPLAY="+display,
			"XDG_RUNTIME_DIR="+runtime, "XDG_CURRENT_DESKTOP=Mothership",
			"XDG_SESSION_TYPE=wayland", "GDK_BACKEND=wayland",
			"DBUS_SESSION_BUS_ADDRESS="+address, "PIPEWIRE_RUNTIME_DIR="+pipewire)
	}
	start := func(cmd *exec.Cmd) (func(), error) {
		cmd.Stderr = stderr
		if err := cmd.Start(); err != nil {
			return nil, err
		}
		return func() {
			_ = cmd.Process.Kill()
			_ = cmd.Wait()
		}, nil
	}
	waitCtx, cancel := context.WithTimeout(ctx, 4*time.Second)
	defer cancel()
	waitFor := func(name string) error {
		cmd := exec.CommandContext(waitCtx, "gdbus", "wait", "--address", address, name)
		if out, err := cmd.CombinedOutput(); err != nil {
			return fmt.Errorf("waiting for %s: %w %s", name, err, out)
		}
		return nil
	}
	gtk := exec.CommandContext(ctx, backend)
	setEnv(gtk)
	stopGTK, err := start(gtk)
	if err != nil {
		return nil, 0, err
	}
	if err = waitFor(backendName); err != nil {
		stopGTK()
		return nil, 0, err
	}
	// The ScreenCast backend reaches PipeWire in the user's real runtime dir.
	stopCast := func() {}
	if xdpw != "" {
		hold, release, err := os.Pipe()
		if err != nil {
			return nil, 0, err
		}
		cast := exec.CommandContext(ctx, "/bin/sh", "-c", `read _ <&3; exec "$0" "$@"`, xdpw, "-c",
			filepath.Join(configDir, "xdpw.conf"))
		cast.ExtraFiles = []*os.File{hold}
		setEnv(cast)
		stopped, err := start(cast)
		hold.Close()
		if err == nil && announce != nil {
			if err = announce(cast.Process.Pid); err == nil {
				err = WaylandSync(display, 2*time.Second)
			}
		}
		release.Close()
		if err != nil {
			if stopped != nil {
				stopped()
			}
			fmt.Fprintln(stderr, "mothership: Transmit unavailable: xdg-desktop-portal-wlr:", err)
		} else if err := waitFor(castBackendName); err != nil {
			stopped()
			fmt.Fprintln(stderr, "mothership: Transmit unavailable:", err)
		} else {
			stopCast, castPID = stopped, cast.Process.Pid
		}
	}
	desktop := exec.CommandContext(ctx, portal)
	setEnv(desktop)
	desktop.Env = append(desktop.Env,
		"XDG_DESKTOP_PORTAL_DIR="+configDir, "NIX_XDG_DESKTOP_PORTAL_DIR="+configDir)
	stopDesktop, err := start(desktop)
	if err != nil {
		stopCast()
		stopGTK()
		return nil, 0, err
	}
	stop = func() { stopDesktop(); stopCast(); stopGTK() }
	if err = waitFor(frontendName); err != nil {
		stop()
		return nil, 0, err
	}
	return stop, castPID, nil
}
