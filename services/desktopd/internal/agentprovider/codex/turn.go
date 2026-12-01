package codex

import (
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"strings"
	"time"

	"mothership-wm/services/desktopd/internal/agentprovider"
)

type providerTurn struct {
	ID     string
	Status string
	Error  *struct{ Message string }
	Items  []providerItem
}

type providerItem struct {
	Type, ID, Text, Phase string
	Changes               []struct{ Path string }
}

type turnFrame struct {
	ThreadID, TurnID, ItemID, Delta string
	Item                            providerItem
	Turn                            providerTurn
}

type turnStream struct {
	server     *appServer
	request    agentprovider.Request
	emit       func(agentprovider.Event) error
	threadID   string
	turnID     string
	started    bool
	terminal   bool
	lastAnswer string
	lastText   string
	deltaItem  string
	deltaText  strings.Builder
	sawDelta   map[string]bool
	requests   map[string]bool
	filePaths  map[string][]string
	replies    chan serverReply
}

func runTurn(ctx context.Context, server *appServer, request agentprovider.Request, thread nativeThread, emit func(agentprovider.Event) error) error {
	params, err := turnParams(request, thread)
	if err != nil {
		return err
	}
	stream := &turnStream{
		server: server, request: request, emit: emit, threadID: thread.ID,
		sawDelta: make(map[string]bool), requests: make(map[string]bool),
		filePaths: make(map[string][]string), replies: make(chan serverReply, maxTurnRequests),
	}
	ctx, cancelCallbacks := context.WithCancel(ctx)
	defer cancelCallbacks()

	startID, err := server.request(ctx, "turn/start", params)
	if err != nil {
		return err
	}
	startTimer := time.NewTimer(requestTimeout)
	defer startTimer.Stop()
	startDeadline := startTimer.C
	cancelSignal := ctx.Done()
	var stopDeadline <-chan time.Time
	var interruptSent bool
	for {
		select {
		case <-cancelSignal:
			cancelSignal = nil
			cancelCallbacks()
			timer := time.NewTimer(interruptGrace)
			defer timer.Stop()
			stopDeadline = timer.C
		case <-startDeadline:
			return errors.New("Codex did not acknowledge turn/start")
		case <-stopDeadline:
			return fmt.Errorf("Codex did not confirm interruption: %w", ctx.Err())
		case reply := <-stream.replies:
			if ctx.Err() != nil {
				continue
			}
			if err := server.reply(ctx, reply.frame, reply.result, reply.err); err != nil {
				return err
			}
		case frame, open := <-server.frames:
			if !open {
				return server.connectionError()
			}
			if frame.Method == "" && string(frame.ID) == startID {
				startDeadline = nil
				var response struct{ Turn providerTurn }
				if err := decodeResult(frame, "turn/start", &response); err != nil {
					return err
				}
				if err := stream.bind(response.Turn.ID); err != nil {
					return err
				}
			} else if err := stream.handle(ctx, frame, stopDeadline != nil); err != nil {
				if !stream.terminal {
					_ = stream.interrupt()
				}
				return err
			}
			if stream.terminal {
				return nil
			}
		}
		if stopDeadline != nil && !interruptSent && stream.turnID != "" {
			if err := stream.interrupt(); err != nil {
				return err
			}
			interruptSent = true
		}
	}
}

func (t *turnStream) bind(id string) error {
	if id == "" || t.turnID != "" && t.turnID != id {
		return errors.New("Codex returned an unexpected turn identifier")
	}
	t.turnID = id
	return nil
}

func (t *turnStream) interrupt() error {
	if t.turnID == "" {
		return nil
	}
	ctx, cancel := context.WithTimeout(context.Background(), interruptGrace)
	defer cancel()
	_, err := t.server.request(ctx, "turn/interrupt", map[string]string{"threadId": t.threadID, "turnId": t.turnID})
	return err
}

func (t *turnStream) publish(kind agentprovider.Kind, text string) error {
	return t.emit(agentprovider.Event{Kind: kind, SessionID: t.threadID, TurnID: t.turnID, Text: text})
}

func (t *turnStream) markStarted() error {
	if t.started {
		return nil
	}
	t.started = true
	return t.publish(agentprovider.Started, "")
}

func (t *turnStream) handle(ctx context.Context, frame rpcMessage, stopping bool) error {
	if frame.Method == "" {
		return nil
	}
	var params turnFrame
	if err := json.Unmarshal(frame.Params, &params); err != nil {
		if hasID(frame.ID) {
			return t.server.reply(ctx, frame, nil, &rpcError{Code: -32602, Message: "Invalid Codex request parameters"})
		}
		return nil
	}
	if params.ThreadID != t.threadID || (t.turnID != "" && params.TurnID != "" && params.TurnID != t.turnID) {
		if hasID(frame.ID) {
			return t.server.reply(ctx, frame, nil, &rpcError{Code: -32602, Message: "Codex request is outside the active turn"})
		}
		return nil
	}
	if hasID(frame.ID) {
		if stopping {
			return nil
		}
		if t.turnID == "" || params.TurnID != t.turnID {
			return t.server.reply(ctx, frame, nil, &rpcError{Code: -32602, Message: "Codex request has no active turn"})
		}
		return t.handleRequest(ctx, frame)
	}

	switch frame.Method {
	case "turn/started", "turn/completed":
		if t.turnID != "" && params.Turn.ID != t.turnID {
			return nil
		}
		if err := t.bind(params.Turn.ID); err != nil {
			return err
		}
		if frame.Method == "turn/completed" {
			return t.complete(params.Turn)
		}
		return t.markStarted()
	case "item/agentMessage/delta", "item/started", "item/completed":
		if stopping || params.TurnID == "" {
			return nil
		}
		if err := t.bind(params.TurnID); err != nil {
			return err
		}
		if err := t.markStarted(); err != nil {
			return err
		}
		return t.handleItem(frame.Method, params)
	}
	return nil
}

func (t *turnStream) handleItem(method string, params turnFrame) error {
	switch method {
	case "item/agentMessage/delta":
		if params.Delta != "" {
			if t.deltaItem != params.ItemID {
				t.deltaItem = params.ItemID
				t.deltaText.Reset()
			}
			if t.deltaText.Len()+len(params.Delta) <= 64<<10 {
				t.deltaText.WriteString(params.Delta)
			}
			t.sawDelta[params.ItemID] = true
			return t.publish(agentprovider.Delta, params.Delta)
		}
	case "item/completed":
		delete(t.filePaths, params.Item.ID)
		return t.recordAssistant(params.Item)
	case "item/started":
		switch params.Item.Type {
		case "commandExecution":
			return t.publish(agentprovider.Activity, "Running a command")
		case "fileChange":
			var paths []string
			for _, change := range params.Item.Changes {
				if change.Path != "" {
					paths = append(paths, change.Path)
				}
			}
			t.filePaths[params.Item.ID] = paths
			return t.publish(agentprovider.Activity, "Preparing file changes")
		case "mcpToolCall", "dynamicToolCall":
			return t.publish(agentprovider.Activity, "Calling a tool")
		case "webSearch":
			return t.publish(agentprovider.Activity, "Searching the web")
		}
	}
	return nil
}

func (t *turnStream) recordAssistant(item providerItem) error {
	if item.Type != "agentMessage" || item.Text == "" {
		return nil
	}
	t.lastText = item.Text
	if item.Phase == "final_answer" {
		t.lastAnswer = item.Text
	}
	if t.sawDelta[item.ID] {
		return nil
	}
	t.sawDelta[item.ID] = true
	return t.publish(agentprovider.Delta, item.Text)
}

func (t *turnStream) complete(turn providerTurn) error {
	t.terminal = true
	switch turn.Status {
	case "completed":
		if err := t.markStarted(); err != nil {
			return err
		}
		for _, item := range turn.Items {
			if err := t.recordAssistant(item); err != nil {
				return err
			}
		}
		answer := t.lastAnswer
		if answer == "" {
			answer = t.lastText
		}
		if answer == "" {
			answer = t.deltaText.String()
		}
		return t.publish(agentprovider.Completed, answer)
	case "interrupted":
		return t.publish(agentprovider.Interrupted, "")
	case "failed":
		if turn.Error != nil && turn.Error.Message != "" {
			return fmt.Errorf("Codex turn failed: %s", turn.Error.Message)
		}
		return errors.New("Codex turn failed")
	default:
		return fmt.Errorf("Codex sent turn/completed with status %q", turn.Status)
	}
}
