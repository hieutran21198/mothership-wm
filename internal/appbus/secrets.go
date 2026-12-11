package appbus

import (
	"bufio"
	"context"
	"fmt"
	"io"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"time"
)

const SecretServiceBinary = "mothership-secret-service"

func UserBusAddress(runtime string, env map[string]string) string {
	if address := env["DBUS_SESSION_BUS_ADDRESS"]; address != "" {
		return address
	}
	return "unix:path=" + filepath.Join(runtime, "bus")
}

// StartSecretService makes the host credential provider available to apps on
// the private bus for the lifetime of this launcher.
func StartSecretService(ctx context.Context, binary, private, upstream string, stderr io.Writer) (func(), error) {
	cmd := exec.CommandContext(ctx, binary, private, upstream)
	cmd.Stderr = stderr
	out, err := cmd.StdoutPipe()
	if err != nil {
		return nil, err
	}
	if err := cmd.Start(); err != nil {
		return nil, err
	}

	ready := make(chan string, 1)
	exited := make(chan struct{})
	go func() {
		defer close(exited)
		line, _ := bufio.NewReader(out).ReadString('\n')
		ready <- line
		_ = cmd.Wait()
	}()
	stop := func() {
		_ = cmd.Process.Kill()
		<-exited
	}
	select {
	case line := <-ready:
		if line == "READY\n" {
			return stop, nil
		}
	case <-ctx.Done():
	case <-time.After(3 * time.Second):
	}
	stop()
	return nil, fmt.Errorf("relay did not register org.freedesktop.secrets")
}

// NativePromptEnvironment gives the login user's D-Bus-activated prompter a
// Wayland display. Nested sessions already have a desktop to own prompts.
func NativePromptEnvironment(runtime, display, address string) (func(), error) {
	env := append(os.Environ(), "XDG_RUNTIME_DIR="+runtime, "DBUS_SESSION_BUS_ADDRESS="+address)
	run := func(name string, args ...string) ([]byte, error) {
		ctx, cancel := context.WithTimeout(context.Background(), 2*time.Second)
		defer cancel()
		cmd := exec.CommandContext(ctx, name, args...)
		cmd.Env = env
		return cmd.Output()
	}
	currentDisplay := func() (string, bool, error) {
		out, err := run("systemctl", "--user", "show-environment")
		if err != nil {
			return "", false, err
		}
		for _, line := range strings.Split(string(out), "\n") {
			if value, found := strings.CutPrefix(line, "WAYLAND_DISPLAY="); found {
				return value, true, nil
			}
		}
		return "", false, nil
	}

	previous, existed, err := currentDisplay()
	if err != nil {
		return nil, err
	}
	update := func(value string) error {
		_, err := run("dbus-update-activation-environment", "--systemd", "WAYLAND_DISPLAY="+value)
		return err
	}
	restore := func() {
		_ = update(previous)
		if !existed {
			_, _ = run("systemctl", "--user", "unset-environment", "WAYLAND_DISPLAY")
		}
	}
	if err := update(display); err != nil {
		restore()
		return nil, err
	}
	return func() {
		if current, _, err := currentDisplay(); err == nil && current == display {
			restore()
		}
	}, nil
}
