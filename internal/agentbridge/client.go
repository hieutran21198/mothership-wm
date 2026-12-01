// Package agentbridge connects an external agent runtime to desktopd. It
// holds the agent's session, keeps its view of the desktop current from the
// event stream, and serves that to the runtime as MCP tools. It adds no
// policy: desktopd decides what an agent may do.
package agentbridge

import (
	"context"
	"encoding/json"
	"errors"
	"net"
	"os"
	"sync"
	"time"

	"mothership-wm/internal/domainipc"
)

// Failure is a desktopd rejection with its stable code.
type Failure struct{ Code, Message string }

func (f *Failure) Error() string { return f.Message }

// SocketPath is desktopd's socket for the Mothership session this process runs in.
func SocketPath() (string, error) {
	path, err := domainipc.Path(os.Getenv("XDG_RUNTIME_DIR"))
	if err != nil {
		return "", err
	}
	if _, err := os.Stat(path); err != nil {
		return "", errors.New("Mothership is not running in this session")
	}
	return path, nil
}

func exchange(c *net.UnixConn, id uint64, method string, body any, wait time.Duration) (json.RawMessage, error) {
	raw, err := json.Marshal(body)
	if err != nil {
		return nil, err
	}
	if err := domainipc.WriteJSON(c, domainipc.Request{ID: id, Method: method, Body: raw}); err != nil {
		return nil, err
	}
	_ = c.SetReadDeadline(time.Now().Add(wait))
	packet, err := domainipc.Read(c)
	if err != nil {
		return nil, err
	}
	reply, err := domainipc.Decode[domainipc.Response]([]byte(packet))
	if err != nil || reply.ID != id {
		return nil, errors.New("invalid desktopd response")
	}
	if reply.Error != nil {
		return nil, &Failure{Code: reply.Error.Code, Message: reply.Error.Message}
	}
	return reply.Body, nil
}

// Call makes one request on its own connection and returns the reply body.
func Call(ctx context.Context, path, method string, body any, wait time.Duration) (json.RawMessage, error) {
	c, err := domainipc.Dial(ctx, path)
	if err != nil {
		return nil, err
	}
	defer c.Close()
	stop := context.AfterFunc(ctx, func() { c.Close() })
	defer stop()
	return exchange(c, 1, method, body, wait)
}

// Session is one agent's connection. desktopd shows the agent as connected
// for as long as it stays open.
type Session struct {
	Welcome domainipc.AgentWelcome
	mu      sync.Mutex
	conn    *net.UnixConn
	next    uint64
}

// Connect opens an agent session.
func Connect(ctx context.Context, path string, hello domainipc.AgentConnectBody) (*Session, error) {
	c, err := domainipc.Dial(ctx, path)
	if err != nil {
		return nil, err
	}
	body, err := exchange(c, 1, domainipc.AgentConnectMethod, hello, 2*domainipc.Timeout)
	if err != nil {
		c.Close()
		return nil, err
	}
	welcome, err := domainipc.Decode[domainipc.AgentWelcome](body)
	if err != nil {
		c.Close()
		return nil, err
	}
	return &Session{Welcome: welcome, conn: c, next: 1}, nil
}

// sessionWait covers a command that waits for the WM and then the Panel.
const sessionWait = 12 * time.Second

// Call runs one session request. Requests are answered in order.
func (s *Session) Call(method string, body any) (json.RawMessage, error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	s.next++
	return exchange(s.conn, s.next, method, body, sessionWait)
}

func (s *Session) Close() { _ = s.conn.Close() }
