package codex

import (
	"bufio"
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"os"
	"os/exec"
	"strconv"
	"syscall"
	"time"
)

const (
	requestTimeout = 15 * time.Second
	interruptGrace = 3 * time.Second
	maxFrameSize   = 8 << 20
)

type rpcMessage struct {
	ID     json.RawMessage `json:"id,omitempty"`
	Method string          `json:"method,omitempty"`
	Params json.RawMessage `json:"params,omitempty"`
	Result json.RawMessage `json:"result,omitempty"`
	Error  *rpcError       `json:"error,omitempty"`
}

type rpcError struct {
	Code    int    `json:"code"`
	Message string `json:"message"`
}

type appServer struct {
	process *exec.Cmd
	cancel  context.CancelFunc
	input   io.WriteCloser
	output  io.ReadCloser
	frames  chan rpcMessage
	readErr error // Set before frames closes.
	nextID  uint64
}

func openServer(executable, workspace string) (*appServer, error) {
	lifetime, cancel := context.WithCancel(context.Background())
	cmd := exec.CommandContext(lifetime, executable, "app-server")
	cmd.Dir = workspace
	cmd.Stderr = io.Discard
	cmd.WaitDelay = time.Second
	// desktopd is the owner of this private subprocess. The kernel also
	// terminates the transport if desktopd exits before it can close stdio.
	cmd.SysProcAttr = &syscall.SysProcAttr{Pdeathsig: syscall.SIGTERM, Setpgid: true}
	cmd.Cancel = func() error {
		// Force-close only this turn's private process group if native
		// interruption or a clean stdio shutdown failed to settle it.
		err := syscall.Kill(-cmd.Process.Pid, syscall.SIGKILL)
		if errors.Is(err, syscall.ESRCH) {
			return os.ErrProcessDone
		}
		return err
	}
	input, err := cmd.StdinPipe()
	if err != nil {
		cancel()
		return nil, err
	}
	output, err := cmd.StdoutPipe()
	if err != nil {
		cancel()
		input.Close()
		return nil, err
	}
	if err := cmd.Start(); err != nil {
		cancel()
		input.Close()
		output.Close()
		return nil, fmt.Errorf("start Codex App Server: %w", err)
	}
	server := &appServer{process: cmd, cancel: cancel, input: input, output: output, frames: make(chan rpcMessage, 32)}
	go server.read(lifetime, output)
	return server, nil
}

func (s *appServer) read(ctx context.Context, output io.Reader) {
	defer close(s.frames)
	scanner := bufio.NewScanner(output)
	scanner.Buffer(make([]byte, 64<<10), maxFrameSize)
	for scanner.Scan() {
		var frame rpcMessage
		if err := json.Unmarshal(scanner.Bytes(), &frame); err != nil {
			s.readErr = fmt.Errorf("invalid Codex App Server frame: %w", err)
			return
		}
		select {
		case s.frames <- frame:
		case <-ctx.Done():
			return
		}
	}
	s.readErr = scanner.Err()
}

func (s *appServer) close() {
	// stdio closes the private connection after a finished turn. Give App Server
	// a chance to flush the native conversation before forcefully ending it.
	s.input.Close()
	timer := time.AfterFunc(interruptGrace, func() {
		s.cancel()
		_ = s.output.Close()
	})
	defer timer.Stop()
	defer s.cancel()
	for range s.frames {
		// Keep draining while App Server shuts down.
	}
	_ = s.process.Wait()
}

func (s *appServer) send(ctx context.Context, frame any) error {
	if err := ctx.Err(); err != nil {
		return err
	}
	if pipe, ok := s.input.(*os.File); ok {
		deadline := time.Now().Add(requestTimeout)
		if bound, ok := ctx.Deadline(); ok && bound.Before(deadline) {
			deadline = bound
		}
		_ = pipe.SetWriteDeadline(deadline)
	}
	if err := json.NewEncoder(s.input).Encode(frame); err != nil {
		return fmt.Errorf("write to Codex App Server: %w", err)
	}
	return nil
}

func (s *appServer) request(ctx context.Context, method string, params any) (string, error) {
	s.nextID++
	id := strconv.FormatUint(s.nextID, 10)
	return id, s.send(ctx, struct {
		ID     json.RawMessage `json:"id"`
		Method string          `json:"method"`
		Params any             `json:"params"`
	}{json.RawMessage(id), method, params})
}

func (s *appServer) reply(ctx context.Context, frame rpcMessage, result any, rpcErr *rpcError) error {
	return s.send(ctx, struct {
		ID     json.RawMessage `json:"id"`
		Result any             `json:"result,omitempty"`
		Error  *rpcError       `json:"error,omitempty"`
	}{frame.ID, result, rpcErr})
}

func (s *appServer) call(ctx context.Context, method string, params, result any) error {
	ctx, cancel := context.WithTimeout(ctx, requestTimeout)
	defer cancel()
	id, err := s.request(ctx, method, params)
	if err != nil {
		return err
	}
	for {
		select {
		case <-ctx.Done():
			return fmt.Errorf("Codex %s: %w", method, ctx.Err())
		case frame, open := <-s.frames:
			if !open {
				return s.connectionError()
			}
			if frame.Method != "" && hasID(frame.ID) {
				err := s.reply(ctx, frame, nil, &rpcError{Code: -32601, Message: "No active Mothership turn"})
				if err != nil {
					return err
				}
				continue
			}
			if frame.Method == "" && string(frame.ID) == id {
				return decodeResult(frame, method, result)
			}
		}
	}
}

func (s *appServer) connectionError() error {
	if s.readErr != nil {
		return s.readErr
	}
	return fmt.Errorf("Codex App Server disconnected: %w", io.ErrUnexpectedEOF)
}

func hasID(id json.RawMessage) bool {
	return len(id) > 0 && string(id) != "null"
}

func decodeResult(frame rpcMessage, method string, value any) error {
	if frame.Error != nil {
		return fmt.Errorf("Codex %s (%d): %s", method, frame.Error.Code, frame.Error.Message)
	}
	if err := json.Unmarshal(frame.Result, value); err != nil {
		return fmt.Errorf("decode Codex %s result: %w", method, err)
	}
	return nil
}

func (s *appServer) initialize(ctx context.Context) error {
	var result json.RawMessage
	if err := s.call(ctx, "initialize", map[string]any{
		"clientInfo": map[string]string{"name": "mothership", "title": "Mothership", "version": "0.1.0"},
		"capabilities": map[string]any{
			"experimentalApi": true, "requiredHumanApproval": true,
			"optOutNotificationMethods": []string{
				"item/commandExecution/outputDelta", "item/fileChange/outputDelta",
				"item/reasoning/textDelta", "item/reasoning/summaryTextDelta", "thread/tokenUsage/updated",
			},
		},
	}, &result); err != nil {
		return err
	}
	return s.send(ctx, rpcMessage{Method: "initialized"})
}
