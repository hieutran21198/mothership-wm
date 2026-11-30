//go:build linux && cgo && panel

package main

import (
	"context"
	"errors"
	"fmt"
	"net"
	"net/url"
	"os"
	"path/filepath"
	"syscall"
	"time"

	"mothership-wm/internal/domainipc"
)

const browserSocket = "mothership-open-url.sock"

func openSessionURL(runtime, address string) error {
	path, err := domainipc.Path(runtime)
	if err != nil {
		return err
	}
	conn, err := domainipc.Dial(context.Background(), filepath.Join(filepath.Dir(path), browserSocket))
	if err != nil {
		return errors.New("the Mothership browser opener is unavailable")
	}
	defer conn.Close()
	if err := domainipc.Write(conn, address); err != nil {
		return errors.New("could not send the URL to Mothership")
	}
	_ = conn.SetReadDeadline(time.Now().Add(3 * domainipc.Timeout))
	response, err := domainipc.Read(conn)
	if err != nil {
		return errors.New("the Mothership browser opener did not respond")
	}
	if response != "ok" {
		return errors.New(response)
	}
	return nil
}

func serveSessionURLs(ctx context.Context, runtime string, open func(int, string) error) (func(), error) {
	address := &net.UnixAddr{Name: filepath.Join(runtime, browserSocket), Net: "unixpacket"}
	listener, err := net.ListenUnix(address.Net, address)
	if errors.Is(err, syscall.EADDRINUSE) && staleSocket(address.Name) {
		// A replaced Panel that had to be killed leaves its socket behind.
		_ = os.Remove(address.Name)
		listener, err = net.ListenUnix(address.Net, address)
	}
	if err != nil {
		return nil, err
	}
	if err := os.Chmod(address.Name, 0600); err != nil {
		listener.Close()
		return nil, err
	}
	done := make(chan struct{})
	stop := context.AfterFunc(ctx, func() { _ = listener.Close() })
	go func() {
		defer close(done)
		for {
			conn, err := listener.AcceptUnix()
			if err != nil {
				return
			}
			handleSessionURL(ctx, conn, open)
		}
	}()
	return func() {
		stop()
		_ = listener.Close()
		<-done
	}, nil
}

func staleSocket(path string) bool {
	conn, err := net.DialTimeout("unixpacket", path, time.Second)
	if err == nil {
		conn.Close()
		return false
	}
	return errors.Is(err, syscall.ECONNREFUSED)
}

func handleSessionURL(ctx context.Context, conn *net.UnixConn, open func(int, string) error) {
	defer conn.Close()
	stop := context.AfterFunc(ctx, func() { _ = conn.Close() })
	defer stop()
	_ = conn.SetReadDeadline(time.Now().Add(domainipc.Timeout))
	address, err := domainipc.Read(conn)
	if err != nil {
		return
	}
	peer, err := conn.SyscallConn()
	if err != nil {
		return
	}
	var credentials *syscall.Ucred
	err = peer.Control(func(fd uintptr) {
		credentials, _ = syscall.GetsockoptUcred(int(fd), syscall.SOL_SOCKET, syscall.SO_PEERCRED)
	})
	if err != nil || credentials == nil || credentials.Uid != uint32(os.Geteuid()) {
		return
	}
	response := "ok"
	if err := open(int(credentials.Pid), address); err != nil {
		response = err.Error()
	}
	_ = domainipc.Write(conn, response)
}

func (c *controller) openTerminalURL(pid int, address string) error {
	target, err := url.Parse(address)
	if err != nil || target.Hostname() == "" || (target.Scheme != "http" && target.Scheme != "https") {
		return errors.New("expected an HTTP or HTTPS URL")
	}
	_, reply, closeConn, err := connection(c.ctx, c.path, domainipc.SnapshotMethod, 1, domainipc.Empty{})
	closeConn()
	if err != nil {
		return err
	}
	snapshot, err := domainipc.Decode[domainipc.Snapshot](reply.Body)
	if err != nil || !snapshot.WMReady {
		return errors.New("the Mothership window manager is unavailable")
	}
	node, ok := launchSourceNode(snapshot, pid, procAudioParent)
	if !ok {
		return errors.New("could not identify the terminal's Node")
	}
	token := newGridLaunchToken()
	_, _, closeConn, err = connection(c.ctx, c.path, domainipc.TrackLaunchMethod, 1, domainipc.TrackLaunchBody{
		Session: snapshot.Session, Token: token,
	})
	closeConn()
	if err != nil {
		return fmt.Errorf("could not track the new Brave window: %w", err)
	}
	if _, err := apps.start(openBrave, node != "", token, address); err != nil {
		return err
	}
	go attachGridWindow(c, snapshot.Session, node, 12*time.Second, func(windows []domainipc.Window) uint64 {
		for _, window := range windows {
			if window.Mapped && window.LaunchToken == token {
				return window.ID
			}
		}
		return 0
	}, func(uint64, bool) {})
	return nil
}
