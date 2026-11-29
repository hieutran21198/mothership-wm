// Package appbus isolates application integration from the parent desktop.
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

const AddressEnv = "MOTHERSHIP_APP_BUS_ADDRESS"

func Start(ctx context.Context, runtime string, env map[string]string) (string, func(), error) {
	dir, err := os.MkdirTemp(runtime, "mht-bus-")
	if err != nil {
		return "", nil, err
	}
	// Only owned app launches receive this address. Allow GLib to save user
	// preferences without importing the host's service directories.
	activation, err := dconfActivation(dir, env)
	if err != nil {
		_ = os.RemoveAll(dir)
		return "", nil, err
	}
	conf := `<busconfig><type>session</type><listen>unix:path=SOCKET</listen><auth>EXTERNAL</auth>
<policy context="default">
<allow send_destination="*"/><allow receive_sender="*"/><allow own="*"/>
</policy>` + activation + "</busconfig>"
	sock := filepath.Join(dir, "bus")
	conf = strings.Replace(conf, "SOCKET", escapeXML(sock), 1)
	path := filepath.Join(dir, "bus.conf")
	if err = os.WriteFile(path, []byte(conf), 0600); err != nil {
		_ = os.RemoveAll(dir)
		return "", nil, err
	}
	cmd := exec.CommandContext(ctx, "dbus-daemon", "--nofork", "--config-file="+path, "--print-address=1")
	cmd.Env = append(os.Environ(), "XDG_RUNTIME_DIR="+runtime)
	out, err := cmd.StdoutPipe()
	if err != nil {
		_ = os.RemoveAll(dir)
		return "", nil, err
	}
	cmd.Stderr = os.Stderr
	if err = cmd.Start(); err != nil {
		_ = os.RemoveAll(dir)
		return "", nil, err
	}
	stop := func() { _ = cmd.Process.Kill(); _ = cmd.Wait(); _ = os.RemoveAll(dir) }
	got := make(chan string, 1)
	go func() {
		r := bufio.NewReader(out)
		line, _ := r.ReadString('\n')
		got <- strings.TrimSpace(line)
		_, _ = io.Copy(io.Discard, r)
	}()
	select {
	case address := <-got:
		if strings.HasPrefix(address, "unix:path=") {
			return address, stop, nil
		}
	case <-ctx.Done():
	case <-time.After(3 * time.Second):
	}
	stop()
	return "", nil, fmt.Errorf("private application bus did not start")
}

func dconfActivation(dir string, env map[string]string) (string, error) {
	const name = "ca.desrt.dconf"
	executable := installedService(env, name)
	if executable == "" {
		return "", nil
	}
	services := filepath.Join(dir, "services")
	if err := os.Mkdir(services, 0700); err != nil {
		return "", err
	}
	entry := "[D-BUS Service]\nName=" + name + "\nExec=" + executable + "\n"
	if err := os.WriteFile(filepath.Join(services, name+".service"), []byte(entry), 0600); err != nil {
		return "", err
	}
	return "<servicedir>" + escapeXML(services) + "</servicedir>", nil
}

func escapeXML(path string) string {
	return strings.NewReplacer("&", "&amp;", "<", "&lt;", ">", "&gt;").Replace(path)
}
