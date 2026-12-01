package unixapi

import (
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"net"
	"os"
	"path/filepath"
	"strconv"
	"strings"
	"sync"
	"syscall"
	"time"

	"mothership-wm/internal/command"
	"mothership-wm/internal/domainipc"
	"mothership-wm/services/desktopd/internal/app"
	"mothership-wm/services/desktopd/internal/domain"
)

var (
	errShellUnavailable = errors.New("the shell is not running; this command needs the Panel")
	errShellTimeout     = errors.New("the shell did not answer; the outcome is unknown")
	errAgentOnly        = errors.New("agents use commands.run on their own session; this method is for the shell")
)

// Variables so tests can stand in for another process.
var (
	shellTimeout = 5 * time.Second
	waitLimit    = 30 * time.Second

	peerProcess = func(c *net.UnixConn) int {
		raw, err := c.SyscallConn()
		if err != nil {
			return 0
		}
		pid := 0
		_ = raw.Control(func(fd uintptr) {
			if cred, err := syscall.GetsockoptUcred(int(fd), syscall.SOL_SOCKET, syscall.SO_PEERCRED); err == nil {
				pid = int(cred.Pid)
			}
		})
		return pid
	}
	processParent = func(pid int) int {
		data, err := os.ReadFile(filepath.Join("/proc", strconv.Itoa(pid), "stat"))
		if err != nil || len(data) > 4096 {
			return 0
		}
		tail := strings.LastIndexByte(string(data), ')')
		if tail < 0 {
			return 0
		}
		fields := strings.Fields(string(data[tail+1:]))
		if len(fields) < 2 {
			return 0
		}
		parent, _ := strconv.Atoi(fields[1])
		return parent
	}
	// trustedShell reports whether pid is this session's Panel: the Panel
	// binary, started by the same launcher or from the same build.
	trustedShell = func(pid int) bool {
		if pid <= 1 {
			return false
		}
		peer, err := os.Readlink(filepath.Join("/proc", strconv.Itoa(pid), "exe"))
		if err != nil || filepath.Base(peer) != "mothership-command-center" {
			return false
		}
		if parent := os.Getppid(); parent > 1 && processParent(pid) == parent {
			return true
		}
		self, err := os.Executable()
		return err == nil && filepath.Dir(self) == filepath.Dir(peer)
	}
)

// ancestry lists a process and its parents, nearest first.
func ancestry(pid int) []int {
	var out []int
	for depth := 0; pid > 1 && depth < 24; depth++ {
		out = append(out, pid)
		pid = processParent(pid)
	}
	return out
}

// agentPeer names the live agent whose process tree the peer belongs to.
func (d *desktop) agentPeer(c *net.UnixConn) string {
	if !d.service.HasLiveAgents() {
		return ""
	}
	return d.service.AgentForProcess(ancestry(peerProcess(c)))
}

// shellOnly lists the methods an agent's process tree may not call. An
// agent changes the desktop only through its session, where every command
// passes the policy.
func shellOnly(method string) bool {
	switch method {
	case domainipc.SnapshotMethod, domainipc.SubscribeMethod, domainipc.ShortcutsGetMethod, domainipc.MissionsGetMethod,
		domainipc.AgentConnectMethod, domainipc.AgentWaitMethod, domainipc.AgentReportMethod:
		return false
	}
	return true
}

type shellPeer struct {
	conn    *net.UnixConn
	mu      sync.Mutex
	next    uint64
	pending map[uint64]chan string
	done    chan struct{}
}

// serveShell keeps the Panel's executor connection. The newest one wins,
// so a replaced Panel takes over without a desktopd restart.
func (d *desktop) serveShell(ctx context.Context, c *net.UnixConn, id uint64) {
	if !trustedShell(peerProcess(c)) {
		sendFailure(c, id, "forbidden", "only this session's Panel executes shell commands")
		return
	}
	peer := &shellPeer{conn: c, pending: make(map[uint64]chan string), done: make(chan struct{})}
	d.mu.Lock()
	previous := d.shell
	d.shell = peer
	d.mu.Unlock()
	if previous != nil {
		_ = previous.conn.Close()
	}
	defer func() {
		d.mu.Lock()
		if d.shell == peer {
			d.shell = nil
		}
		d.mu.Unlock()
		close(peer.done)
	}()
	sendSuccess(c, id)
	_ = c.SetReadDeadline(time.Time{})
	stop := context.AfterFunc(ctx, func() { c.Close() })
	defer stop()
	for {
		packet, err := domainipc.Read(c)
		if err != nil {
			return
		}
		result, err := domainipc.Decode[domainipc.ShellResult]([]byte(packet))
		if err != nil {
			return
		}
		peer.mu.Lock()
		reply := peer.pending[result.Run]
		delete(peer.pending, result.Run)
		peer.mu.Unlock()
		if reply != nil {
			reply <- result.Error
		}
	}
}

// relay asks the Panel to execute one command it owns and waits for the result.
func (d *desktop) relay(run domainipc.ShellRun) error {
	d.mu.Lock()
	peer := d.shell
	d.mu.Unlock()
	if peer == nil {
		return errShellUnavailable
	}
	reply := make(chan string, 1)
	peer.mu.Lock()
	peer.next++
	run.Run = peer.next
	peer.pending[run.Run] = reply
	peer.mu.Unlock()
	defer func() {
		peer.mu.Lock()
		delete(peer.pending, run.Run)
		peer.mu.Unlock()
	}()
	if err := domainipc.WriteJSON(peer.conn, run); err != nil {
		return errShellUnavailable
	}
	timer := time.NewTimer(shellTimeout)
	defer timer.Stop()
	select {
	case message := <-reply:
		if message != "" {
			return errors.New(message)
		}
		return nil
	case <-timer.C:
		return errShellTimeout
	case <-peer.done:
		return errShellUnavailable
	}
}

// agentSession serves one agent for as long as its connection stays open.
func (d *desktop) agentSession(ctx context.Context, c *net.UnixConn, req domainipc.Request) {
	b, err := domainipc.Decode[domainipc.AgentConnectBody](req.Body)
	if err != nil {
		sendFailure(c, req.ID, "invalid_body", "invalid request body")
		return
	}
	welcome, gen, err := d.service.ConnectAgent(b.Name, b.Runtime, b.Task, ancestry(peerProcess(c)), func() { _ = c.Close() })
	if err != nil {
		sendCommandError(c, req.ID, err)
		return
	}
	id := welcome.Agent.ID
	defer d.service.DisconnectAgent(id, gen)
	if sendBody(c, req.ID, welcome) != nil {
		return
	}
	_ = c.SetReadDeadline(time.Time{})
	stop := context.AfterFunc(ctx, func() { c.Close() })
	defer stop()
	for {
		packet, err := domainipc.Read(c)
		if err != nil {
			return
		}
		r, err := domainipc.Decode[domainipc.Request]([]byte(packet))
		if err != nil || r.ID == 0 {
			sendFailure(c, r.ID, "invalid_request", "expected a request with a positive ID, method and body")
			return
		}
		d.agentRequest(c, id, gen, r)
	}
}

func sendBody(c *net.UnixConn, id uint64, value any) error {
	body, _ := json.Marshal(value)
	packet, _ := json.Marshal(domainipc.Response{ID: id, Body: body})
	if len(packet) > domainipc.MaxPacket {
		sendFailure(c, id, "response_too_large", "the response exceeds one packet")
		return errors.New("response too large")
	}
	return domainipc.Write(c, string(packet))
}

func (d *desktop) agentRequest(c *net.UnixConn, agent string, gen uint64, req domainipc.Request) {
	badBody := func() { sendFailure(c, req.ID, "invalid_body", "invalid request body") }
	switch req.Method {
	case domainipc.SnapshotMethod:
		sendSnapshot(c, req.ID, d.service.Snapshot())
	case domainipc.AgentStatusMethod:
		b, err := domainipc.Decode[domainipc.AgentStatusBody](req.Body)
		if err != nil {
			badBody()
			return
		}
		if err := d.service.AgentStatus(agent, gen, b.State, b.Activity, b.Task, domainipc.SourceAgent); err != nil {
			sendCommandError(c, req.ID, err)
			return
		}
		sendSuccess(c, req.ID)
	case domainipc.AgentAttachMethod:
		b, err := domainipc.Decode[domainipc.AgentAttachBody](req.Body)
		if err != nil || (b.Node != "" && !domain.ValidName(b.Node)) {
			badBody()
			return
		}
		request, err := d.service.AgentAttach(agent, gen, b.Node)
		if err != nil {
			sendCommandError(c, req.ID, err)
			return
		}
		sendRunResult(c, req.ID, request)
	case domainipc.AgentAskMethod:
		b, err := domainipc.Decode[domainipc.AgentAskBody](req.Body)
		if err != nil {
			badBody()
			return
		}
		request, err := d.service.OpenRequest(agent, gen, domainipc.AgentRequest{Kind: b.Kind, Title: b.Title, Detail: b.Detail, Options: b.Options}, nil)
		if err != nil {
			sendCommandError(c, req.ID, err)
			return
		}
		_ = sendBody(c, req.ID, domainipc.RequestRef{Request: request})
	case domainipc.CommandsListMethod:
		b, err := domainipc.Decode[domainipc.CommandsListBody](req.Body)
		if err != nil || b.Offset < 0 {
			badBody()
			return
		}
		_ = sendBody(c, req.ID, commandPage(app.AgentCommands(), b.Offset))
	case domainipc.CommandsRunMethod:
		b, err := domainipc.Decode[domainipc.CommandsRunBody](req.Body)
		if err != nil || (b.Session != "" && !validSession(b.Session)) {
			badBody()
			return
		}
		request, err := d.agentCommand(agent, gen, b)
		if err != nil {
			sendCommandError(c, req.ID, err)
			return
		}
		sendRunResult(c, req.ID, request)
	default:
		sendFailure(c, req.ID, "unknown_method", "unknown agent session method")
	}
}

func sendRunResult(c *net.UnixConn, id, request uint64) {
	result := domainipc.CommandsRunResult{Status: domainipc.RunDone}
	if request != 0 {
		result = domainipc.CommandsRunResult{Status: domainipc.RunApprovalPending, Request: request}
	}
	_ = sendBody(c, id, result)
}

// commandPage returns the entries from offset that fit well inside one packet.
func commandPage(all []domainipc.CommandInfo, offset int) domainipc.CommandsList {
	page := domainipc.CommandsList{Commands: []domainipc.CommandInfo{}}
	size := 0
	for i := offset; i < len(all); i++ {
		row, _ := json.Marshal(all[i])
		if size += len(row) + 1; size > domainipc.MaxPacket*3/4 {
			page.Next = i
			break
		}
		page.Commands = append(page.Commands, all[i])
	}
	return page
}

type agentCommandError struct{ code, message string }

func (e agentCommandError) Error() string { return e.message }

// agentCommand validates and authorizes one command from an agent. It runs
// an allowed command and returns 0; otherwise it opens an approval request
// that holds the exact command and returns the request ID.
func (d *desktop) agentCommand(agent string, gen uint64, b domainipc.CommandsRunBody) (uint64, error) {
	spec, found := command.Lookup(b.Name)
	if !found {
		return 0, agentCommandError{"unknown_command", fmt.Sprintf("unknown command %q", b.Name)}
	}
	if err := spec.Validate(b.Args, command.Context{DefaultNode: true}); err != nil {
		return 0, agentCommandError{"invalid_args", strings.Replace(err.Error(), "Use /", "Use ", 1)}
	}
	target, decision, err := d.service.CommandPolicy(agent, gen, spec, b.Args, b.Node)
	if err != nil {
		return 0, err
	}
	pending := &app.PendingCommand{Name: spec.Name, Args: b.Args, Node: target, Session: b.Session}
	if decision == app.AgentAllowed {
		return 0, d.runAgentCommand(agent, pending)
	}
	line := strings.TrimSpace(spec.Name + " " + strings.Join(b.Args, " "))
	detail := spec.Description
	if target != "" {
		detail += " · Node " + target
	}
	return d.service.OpenRequest(agent, gen, domainipc.AgentRequest{Kind: domainipc.RequestApproval,
		Title: "Run " + line, Detail: detail, Command: line}, pending)
}

// runAgentCommand executes an authorized command with the operation the
// shell uses for the same name. desktopd runs what it owns; the Panel runs
// the rest for the named Node without changing the human's view.
func (d *desktop) runAgentCommand(agent string, c *app.PendingCommand) error {
	if c.Attach {
		return d.service.AttachAgent(agent, c.Node)
	}
	session, sessionErr := d.service.ResolveHome()
	if c.Session != "" && sessionErr == nil && c.Session != session {
		return domain.ErrStaleSession
	}
	window := func(raw string) (domainipc.WindowRef, error) {
		id, _ := strconv.ParseUint(raw, 10, 64)
		return domainipc.WindowRef{Session: session, WindowID: id}, sessionErr
	}
	switch c.Name {
	case "home":
		return d.focus("")
	case "nodes connect":
		return d.focus(c.Args[0])
	case "nodes new":
		return d.service.CreateNodeFor(agent, 0, c.Args[0])
	case "nodes rename":
		return d.renameNode(c.Args[0], c.Args[1])
	case "nodes delete", "nodes force-delete":
		return d.deleteNode(c.Args[0], c.Name == "nodes force-delete")
	case "windows":
		ref, err := window(c.Args[0])
		if err != nil {
			return err
		}
		return d.focusWindow(ref.Session, ref.WindowID)
	case "windows move":
		ref, err := window(c.Args[1])
		if err != nil {
			return err
		}
		return d.assign(domainipc.AssignBody{Session: ref.Session, WindowID: ref.WindowID, Domain: c.Args[0]})
	case "windows home":
		ref, err := window(c.Args[0])
		if err != nil {
			return err
		}
		return d.unassign(ref.Session, ref.WindowID)
	case "node layout":
		mode, restore := c.Args[0], c.Args[0] == "restore-flow"
		if restore {
			mode = domainipc.Flow
		}
		return d.viewAction(domainipc.LayoutMethod, c.Node, mode, restore)
	case "node next":
		return d.viewAction(domainipc.NextMethod, c.Node, "", false)
	}
	return d.relay(domainipc.ShellRun{Name: c.Name, Args: c.Args, Node: c.Node, Agent: agent})
}

// resolve applies the human's decision and runs an approved command.
func (d *desktop) resolve(b domainipc.AgentsResolveBody) error {
	resolved, err := d.service.ResolveRequest(b.Agent, b.Request, b.Decision, b.Text)
	if err != nil || resolved.Command == nil {
		return err
	}
	result := d.runAgentCommand(resolved.Agent, resolved.Command)
	d.service.CompleteApproval(resolved, result)
	if result != nil {
		return fmt.Errorf("approved, but it failed: %w", result)
	}
	return nil
}

// wait holds one long poll for what the human told an agent.
func (d *desktop) wait(ctx context.Context, c *net.UnixConn, id uint64, b domainipc.AgentWaitBody) {
	limit := time.Duration(b.TimeoutMS) * time.Millisecond
	if b.TimeoutMS < 0 || limit > waitLimit {
		limit = waitLimit
	}
	_ = c.SetReadDeadline(time.Time{})
	closed := make(chan struct{})
	go func() {
		var one [1]byte
		_, _ = c.Read(one[:])
		close(closed)
	}()
	timer := time.NewTimer(limit)
	defer timer.Stop()
	for {
		directives, wake, err := d.service.TakeDirectives(b.Agent, b.Token)
		if err != nil {
			sendCommandError(c, id, err)
			return
		}
		expired := false
		if len(directives) == 0 {
			select {
			case <-wake:
				continue
			case <-timer.C:
				expired = true
			case <-closed:
				return
			case <-ctx.Done():
				return
			}
		}
		if directives == nil {
			directives = []domainipc.Directive{}
		}
		if sendBody(c, id, domainipc.AgentDirectives{Directives: directives}) != nil && !expired {
			d.service.RequeueDirectives(b.Agent, directives)
		}
		return
	}
}

// agentMethod handles the one-shot agent methods and reports whether it did.
func (d *desktop) agentMethod(ctx context.Context, c *net.UnixConn, req domainipc.Request) bool {
	badBody := func() { sendFailure(c, req.ID, "invalid_body", "invalid request body") }
	finish := func(err error) {
		if err != nil {
			sendCommandError(c, req.ID, err)
			return
		}
		sendSuccess(c, req.ID)
	}
	switch req.Method {
	case domainipc.AgentConnectMethod:
		d.agentSession(ctx, c, req)
	case domainipc.ShellServeMethod:
		if _, err := domainipc.Decode[domainipc.Empty](req.Body); err != nil {
			badBody()
			return true
		}
		d.serveShell(ctx, c, req.ID)
	case domainipc.AgentWaitMethod:
		b, err := domainipc.Decode[domainipc.AgentWaitBody](req.Body)
		if err != nil || !domainipc.ValidAgentID(b.Agent) {
			badBody()
			return true
		}
		d.wait(ctx, c, req.ID, b)
	case domainipc.AgentReportMethod:
		b, err := domainipc.Decode[domainipc.AgentStatusBody](req.Body)
		if err != nil {
			badBody()
			return true
		}
		agent := d.service.AgentForProcess(ancestry(peerProcess(c)))
		if agent == "" {
			sendCommandError(c, req.ID, app.ErrUnknownAgent)
			return true
		}
		finish(d.service.AgentStatus(agent, 0, b.State, b.Activity, b.Task, domainipc.SourceRuntime))
	case domainipc.AgentsResolveMethod:
		b, err := domainipc.Decode[domainipc.AgentsResolveBody](req.Body)
		if err != nil || !domainipc.ValidAgentID(b.Agent) {
			badBody()
			return true
		}
		finish(d.resolve(b))
	case domainipc.AgentsDirectMethod:
		b, err := domainipc.Decode[domainipc.AgentsDirectBody](req.Body)
		if err != nil || !domainipc.ValidAgentID(b.Agent) {
			badBody()
			return true
		}
		finish(d.service.Direct(b.Agent, b.Kind, b.Text))
	case domainipc.AgentsAttachMethod:
		b, err := domainipc.Decode[domainipc.AgentsAttachBody](req.Body)
		if err != nil || !domainipc.ValidAgentID(b.Agent) || (b.Node != "" && !domain.ValidName(b.Node)) {
			badBody()
			return true
		}
		finish(d.service.AttachAgent(b.Agent, b.Node))
	case domainipc.AgentsDisconnectMethod:
		b, err := domainipc.Decode[domainipc.AgentRef](req.Body)
		if err != nil || !domainipc.ValidAgentID(b.Agent) {
			badBody()
			return true
		}
		finish(d.service.RemoveAgent(b.Agent))
	default:
		return false
	}
	return true
}
