package app

import (
	"encoding/json"
	"errors"
	"fmt"
	"slices"
	"strings"
	"unicode"
	"unicode/utf8"

	"mothership-wm/internal/domainipc"
)

// conversation projects meaningful events from the same journal as task
// inspection. A page ends at an event boundary so a reply never separates
// from the operator message that prompted it.
func (p *coordinatorPreview) conversation(before uint64) domainipc.PreviewView {
	v := domainipc.PreviewView{Revision: p.viewRevision(), Session: previewHomeSession}
	budget := domainipc.MaxPacket - 1024
	if p.native != nil {
		budget -= 4600
	}
	for i := len(p.events) - 1; i >= 0; i-- {
		e := p.events[i]
		if before != 0 && e.Sequence >= before {
			continue
		}
		reply := e.Reply
		if reply == "" {
			reply = previewEventReply(e)
		}
		if p.native != nil {
			reply, e.Prompt = providerPacketText(reply, 4200), providerPacketText(e.Prompt, 4200)
		}
		if reply == "" && e.Prompt == "" {
			continue
		}
		m := domainipc.PreviewMessage{
			Sequence: e.Sequence, At: e.At, Kind: e.Kind, Objective: e.Objective, Node: e.Node, Attempt: e.Attempt,
		}
		if e.Kind == "approval.requested" || e.Kind == "goal.blocked" || e.Kind == "goal.ready" {
			m.Request = e.Sequence
		}
		if e.Kind == "redirected" && len(e.Targets) == 1 {
			m.Node, m.Attempt = e.Targets[0].Node, e.Attempt+1
		}
		var messages []domainipc.PreviewMessage
		if reply != "" {
			m.Role, m.Text = "coordinator", reply
			messages = append(messages, m)
		}
		if e.Prompt != "" {
			m.Role, m.Text, m.Request = "operator", e.Prompt, 0
			messages = append(messages, m)
		}
		encoded, _ := json.Marshal(messages)
		if len(v.Messages)+len(messages) > 24 || len(encoded) > budget {
			v.HasEarlier = true
			break
		}
		budget -= len(encoded)
		v.Messages = append(v.Messages, messages...)
	}
	slices.Reverse(v.Messages)
	return v
}

func previewEventReply(e domainipc.PreviewEvent) string {
	switch e.Kind {
	case "goal.blocked", "goal.ready":
		return e.Text
	case "goal.accepted":
		return "You accepted the goal's result."
	case "goal.completion":
		return "Completion for this goal is now set to " + e.Completion + "."
	case "approval.requested":
		return fmt.Sprintf("%s needs a decision. %s", e.Node, e.Text)
	case "result":
		return fmt.Sprintf("%s reported back. %s", e.Node, e.Text)
	case "failed", "interrupted":
		return e.Node + " · " + e.Text
	case "approval.granted", "approval.denied", "cancelled", "retried", "guidance":
		return e.Node + " · " + e.Text
	case "completed":
		return "I've marked that objective complete."
	default:
		return ""
	}
}

type previewConversation struct {
	service *Service
	event   domainipc.PreviewEvent
}

func (s *Service) sayPreview(c domainipc.PreviewCommand) (domainipc.PreviewReceipt, error) {
	if c.Key == "" || len(c.Key) > 64 || !utf8.ValidString(c.Key) || strings.ContainsFunc(c.Key, unicode.IsSpace) || strings.ContainsFunc(c.Key, unicode.IsControl) {
		return domainipc.PreviewReceipt{}, errors.New("a message requires a request key")
	}
	for _, e := range s.coordinatorPreview.events {
		if e.Key == c.Key {
			return domainipc.PreviewReceipt{Objective: e.Objective, Revision: e.Sequence}, nil
		}
	}
	text, err := previewInput(c.Text)
	if err != nil {
		return domainipc.PreviewReceipt{}, err
	}
	if c.Completion != "" && !validGoalCompletion(c.Completion) {
		return domainipc.PreviewReceipt{}, errors.New("choose a valid completion mode")
	}
	chat := previewConversation{service: s, event: domainipc.PreviewEvent{
		Kind: "said", Source: "mock coordinator", Key: c.Key, Prompt: text, Completion: c.Completion,
	}}
	intent := previewIntent(text)
	if script := mockAnnouncementScript(intent); script != "" {
		for _, name := range []string{"Docs", "Ops"} {
			if !s.names.Exists(name) {
				return chat.reply("This simulated release needs the Docs and Ops ships.")
			}
		}
		return chat.dispatch(script, []string{"Docs"}, "")
	}
	if intent == "" {
		return chat.reply("I'm here. Tell me what you want to work on, or ask about the fleet.")
	}
	words := strings.Fields(intent)
	verb := words[0]
	switch verb {
	case "open", "create", "add", "make", "start", "set":
		if name, task, recognized := previewNewNode(words); recognized {
			return chat.createNode(name, task)
		}
	case "cancel", "stop", "interrupt", "retry", "approve", "deny", "tell", "redirect", "move", "send":
		return chat.control(verb, intent)
	case "compare", "review", "draft", "check", "investigate", "research", "write", "analyze", "analyse", "outline", "summarize", "summarise":
		return chat.assign(verb, intent)
	}
	if previewPriorityQuestion(intent) {
		return chat.reply("I'd start with release blockers and the handoff owner. We can compare the release notes and test evidence first, then check whether the findings change the handoff.")
	}
	if previewHasPhrase(intent, "what did we decide") || previewHasPhrase(intent, "what were we discussing") {
		for i := len(s.coordinatorPreview.events) - 1; i >= 0; i-- {
			e := s.coordinatorPreview.events[i]
			if e.Kind == "said" && previewPriorityQuestion(previewIntent(e.Prompt)) {
				return chat.reply("We talked about priorities for the release. I suggested reviewing blockers and checking who owns the handoff. You can ask for the status of any assignments we've started.")
			}
		}
	}
	if strings.Contains(intent, "status") || strings.Contains(intent, "working") || previewHasPhrase(intent, "what is running") || previewHasPhrase(intent, "what's running") || previewHasPhrase(intent, "what happened") || previewHasPhrase(intent, "what did") {
		return chat.status(intent)
	}
	if previewHasPhrase(intent, "thank you") || verb == "thanks" {
		return chat.reply("You're welcome. I'm here if you want to follow up or start something else.")
	}
	if verb == "delete" || verb == "publish" || verb == "deploy" || verb == "push" {
		return chat.reply("That changes something outside the preview's review and dispatch scope. We can prepare a draft or inspect an assignment here.")
	}
	if verb == "do" || verb == "fix" || verb == "run" || verb == "delegate" {
		return chat.reply("What outcome would you like me to work toward, and which ship has the right context?")
	}
	return chat.reply("I'm here. We can talk through priorities, check work that's running, or send a review, comparison, or handoff to a ship.")
}

func previewPriorityQuestion(intent string) bool {
	return previewHasPhrase(intent, "what should we prioritize") || previewHasPhrase(intent, "what should we prioritise") || previewHasPhrase(intent, "release priorities")
}

func previewIntent(text string) string {
	text = strings.ToLower(text)
	text = strings.Join(strings.FieldsFunc(text, func(r rune) bool {
		return !unicode.IsLetter(r) && !unicode.IsDigit(r) && r != '\'' && r != '_' && r != '-'
	}), " ")
	for _, prefix := range []string{"please ", "could you ", "can you ", "would you ", "will you ", "please "} {
		text = strings.TrimPrefix(text, prefix)
	}
	return text
}

func previewHasPhrase(intent, phrase string) bool {
	return strings.Contains(" "+intent+" ", " "+phrase+" ")
}

func (c previewConversation) reply(text string) (domainipc.PreviewReceipt, error) {
	c.event.Reply = text
	return c.service.commitPreviewEvent(c.event)
}

func (s *Service) previewNamedNodes(intent string) []string {
	var nodes []string
	for _, name := range s.names.Names() {
		if previewHasPhrase(intent, strings.ToLower(name)) {
			nodes = append(nodes, name)
		}
	}
	return nodes
}

func (s *Service) previewNamedTargets(nodes []string) []domainipc.PreviewTarget {
	targets := make([]domainipc.PreviewTarget, 0, len(nodes))
	for _, node := range nodes {
		targets = append(targets, s.previewNamedTarget(node))
	}
	return targets
}

func (s *Service) previewNamedTarget(node string) domainipc.PreviewTarget {
	return domainipc.PreviewTarget{Node: node, CreatedAt: s.names.Node(node).CreatedAt}
}

func (c previewConversation) assign(verb, intent string) (domainipc.PreviewReceipt, error) {
	s := c.service
	count, script := 1, "Draft with approval"
	switch {
	case verb == "compare":
		count, script = 2, "Parallel comparison"
	case previewHasPhrase(intent, "handoff"):
		script = "Handoff with recovery"
	}
	nodes := s.previewNamedNodes(intent)
	if len(nodes) > count {
		return c.reply("Which ships should I assign? This preview can compare two ships or send a single review or handoff.")
	}
	if len(nodes) == 0 && (previewHasPhrase(intent, "in") || previewHasPhrase(intent, "across")) {
		if !previewHasPhrase(intent, "across two nodes") && !previewHasPhrase(intent, "across two ships") {
			return c.reply("Which of the named ships on Home should I use?")
		}
	}
	if count == 2 && len(nodes) == 1 && previewHasPhrase(intent, "across") {
		return c.reply("Which ship should I compare with " + nodes[0] + "?")
	}
	for _, name := range s.names.Names() {
		if len(nodes) == count {
			break
		}
		if !slices.Contains(nodes, name) && s.previewTargetAvailable(s.previewNamedTarget(name)) == nil {
			nodes = append(nodes, name)
		}
	}
	if len(nodes) < count {
		return c.reply("There aren't enough available ships for that objective. You can name a destination or ask me to open a new ship.")
	}
	return c.dispatch(script, nodes, "")
}

func (c previewConversation) dispatch(script string, nodes []string, prefix string) (domainipc.PreviewReceipt, error) {
	s := c.service
	if len(s.coordinatorPreview.objectives) >= previewMaxObjectives {
		return c.reply(prefix + "This review profile already holds ten objectives.")
	}
	targets := s.previewNamedTargets(nodes)
	for _, target := range targets {
		if err := s.previewTargetAvailable(target); err != nil {
			return c.reply(prefix + err.Error() + ". I can use another ship or wait.")
		}
	}
	e := c.event
	e.Kind, e.Text = "dispatched", "The coordinator dispatched the requested work."
	if len(nodes) == 1 {
		e.Node = nodes[0]
	}
	description := map[string]string{
		"Draft with approval": "review the draft", "Parallel comparison": "compare the evidence independently",
		"Handoff with recovery": "check the handoff", "Workspace handoff": "outline the handoff",
		mockReleaseDraft: "draft the release announcement for Ops to check",
	}[script]
	e.Reply = prefix + fmt.Sprintf("I asked %s to %s. I'll bring the findings back here.", strings.Join(nodes, " and "), description)
	mode := e.Completion
	if mode == "" {
		mode = "automatic"
		if script == "Draft with approval" || script == mockReleaseDraft || previewHasPhrase(previewIntent(e.Prompt), "for my review") {
			mode = "review"
		}
	}
	r, err := s.commitPreviewEvents(domainipc.PreviewEvent{
		Kind: "interpreted", Source: "mock coordinator", Text: e.Prompt, Script: script, Targets: targets,
		Goal: s.coordinatorPreview.revision() + 1, GoalText: e.Prompt, Completion: mode,
	}, e)
	if err == nil {
		for _, node := range nodes {
			s.schedulePreviewAssignment(r.Objective, node, "start")
		}
	}
	return r, err
}

func previewNewNode(words []string) (name, task string, recognized bool) {
	for i, word := range words[1:] {
		if word != "node" && word != "ship" && word != "workspace" {
			continue
		}
		prefix := words[1 : i+1]
		if slices.ContainsFunc(prefix, func(word string) bool {
			return !slices.Contains([]string{"a", "new", "the", "another", "up"}, word)
		}) || (words[0] == "open" && !slices.Contains(prefix, "new") && !slices.Contains(prefix, "another")) {
			return "", "", false
		}
		candidate := words[i+2:]
		separator := slices.Index(candidate, "and")
		if separator >= 0 {
			task = strings.Join(candidate[separator+1:], " ")
			candidate = candidate[:separator]
		}
		for len(candidate) > 0 && slices.Contains([]string{"for", "the", "a", "called", "named"}, candidate[0]) {
			candidate = candidate[1:]
		}
		for i, part := range candidate {
			if part[0] >= 'a' && part[0] <= 'z' {
				candidate[i] = strings.ToUpper(part[:1]) + part[1:]
			}
		}
		return strings.Join(candidate, "-"), task, true
	}
	return "", "", false
}

func (c previewConversation) createNode(name, task string) (domainipc.PreviewReceipt, error) {
	s := c.service
	if !domainipc.ValidNodeName(name) {
		return c.reply("What should I call the new ship? A short name like Migration works.")
	}
	handoff := previewHasPhrase(task, "handoff")
	needed := 1
	if handoff {
		needed = 2
		if len(s.coordinatorPreview.objectives) >= previewMaxObjectives {
			return c.reply("This review profile already holds ten objectives.")
		}
	}
	// The Node and the journal use their existing separate files. Space and
	// duplicate checks precede creation. A retry can reuse an already saved Node.
	if len(s.coordinatorPreview.events)+needed > previewMaxEvents {
		return domainipc.PreviewReceipt{}, errors.New("the preview journal is full")
	}
	for _, existing := range s.names.Names() {
		if strings.EqualFold(existing, name) {
			name = existing
			break
		}
	}
	prefix := name + " is already on Home. "
	if !s.names.Exists(name) {
		if err := s.createNodeLocked(name, ""); err != nil {
			return c.reply("I couldn't open " + name + ". " + err.Error())
		}
		prefix = "I opened " + name + " on Home. "
	}
	c.event.Node = name
	if handoff {
		return c.dispatch("Workspace handoff", []string{name}, prefix)
	}
	return c.reply(prefix + "You can enter it from the fleet.")
}

func (c previewConversation) status(intent string) (domainipc.PreviewReceipt, error) {
	s := c.service
	nodes := s.previewNamedNodes(intent)
	for i := len(s.coordinatorPreview.objectives) - 1; i >= 0; i-- {
		o := s.coordinatorPreview.objectives[i]
		var states []string
		for _, a := range o.Assignments {
			if len(nodes) == 0 || slices.Contains(nodes, a.Target.Node) {
				states = append(states, a.Target.Node+" · "+a.State)
				c.event.Node, c.event.Attempt = a.Target.Node, a.Attempt
				if len(nodes) == 1 && a.Result != "" {
					c.event.Objective = o.ID
					return c.reply(a.Target.Node + " reported back. " + a.Result)
				}
			}
		}
		if len(states) != 0 {
			c.event.Objective = o.ID
			if len(states) > 1 {
				c.event.Node, c.event.Attempt = "", 0
			}
			return c.reply("The latest matching objective is “" + o.Text + "”. " + strings.Join(states, ", ") + ".")
		}
	}
	return c.reply("I don't see a matching assignment yet. You can ask me to review a draft, compare two ships, or check a handoff.")
}

func (c previewConversation) control(verb, intent string) (domainipc.PreviewReceipt, error) {
	if (verb == "move" || verb == "send" || verb == "redirect") && strings.Contains(intent, " to ") {
		source, destination, _ := strings.Cut(intent, " to ")
		return c.redirect(source, destination)
	}
	var op string
	switch verb {
	case "cancel", "stop", "interrupt":
		op = "cancel"
	case "tell":
		op = "steer"
	default:
		op = verb
	}
	match := func(a domainipc.PreviewAssignment) bool {
		switch op {
		case "approve", "deny":
			return a.State == previewWaiting && a.Request != 0
		case "retry":
			return a.Attempt < 3 && (a.State == "Failed" || a.State == "Interrupted" || a.State == previewCancelled)
		default:
			return previewExecuting(a.State)
		}
	}
	nameHint := intent
	if op == "steer" {
		nameHint, _, _ = strings.Cut(intent, " to ")
	}
	if len(c.service.previewNamedNodes(nameHint)) == 0 && !previewRefersToCurrent(nameHint) {
		return c.reply("Which ship do you mean? I need one matching attempt before I can act.")
	}
	o, a := c.findAttempt(nameHint, match)
	if a == nil {
		return c.reply("Which ship do you mean? I need one matching attempt before I can act.")
	}
	cmd := domainipc.PreviewCommand{Op: op, Node: a.Target.Node, Attempt: a.Attempt, Request: a.Request}
	switch op {
	case "cancel":
		c.event.Reply = "I cancelled the simulated attempt in " + a.Target.Node + ". Other work can continue."
	case "retry":
		c.event.Reply = "I started another attempt in " + a.Target.Node + "."
	case "approve", "deny":
		c.event.Reply = "I recorded your decision for " + a.Target.Node + "'s simulated save."
	case "steer":
		_, guidance, ok := strings.Cut(c.event.Prompt, " to ")
		if !ok || guidance == "" {
			return c.reply("What guidance should I pass to " + a.Target.Node + "?")
		}
		cmd.Text = guidance
		c.event.Reply = "I passed that guidance to " + a.Target.Node + "'s current attempt."
	default:
		return c.reply("Tell me the ship and whether to stop, retry, or send it guidance.")
	}
	receipt, err := c.service.commandPreviewAttempt(o, cmd, c.event)
	if err != nil {
		return c.reply(err.Error())
	}
	return receipt, nil
}

func previewRefersToCurrent(intent string) bool {
	_, rest, _ := strings.Cut(intent, " ")
	return slices.Contains([]string{"", "it", "this", "that", "this attempt", "that attempt", "the current attempt", "the save"}, rest)
}

func (c previewConversation) findAttempt(intent string, eligible func(domainipc.PreviewAssignment) bool) (*domainipc.PreviewObjective, *domainipc.PreviewAssignment) {
	nodes := c.service.previewNamedNodes(intent)
	var found *domainipc.PreviewObjective
	var candidate *domainipc.PreviewAssignment
	for i := range c.service.coordinatorPreview.objectives {
		o := &c.service.coordinatorPreview.objectives[i]
		for j := range o.Assignments {
			a := &o.Assignments[j]
			if eligible(*a) && (len(nodes) == 0 || slices.Contains(nodes, a.Target.Node)) {
				if candidate != nil {
					return nil, nil
				}
				found, candidate = o, a
			}
		}
	}
	return found, candidate
}

func (c previewConversation) redirect(source, destination string) (domainipc.PreviewReceipt, error) {
	s := c.service
	if len(s.previewNamedNodes(source)) == 0 && !previewRefersToCurrent(source) {
		return c.reply("Name the active ship and one destination, such as “redirect Ops to Docs”.")
	}
	nodes := s.previewNamedNodes(destination)
	o, a := c.findAttempt(source, func(a domainipc.PreviewAssignment) bool { return previewExecuting(a.State) && a.Attempt < 3 })
	if len(nodes) != 1 || a == nil {
		return c.reply("Name the active ship and one destination, such as “redirect Ops to Docs”.")
	}
	target := s.previewNamedTarget(nodes[0])
	if target.Node == a.Target.Node || previewAssignment(o, target.Node) != nil {
		return c.reply("That objective already has an assignment in " + target.Node + ".")
	}
	if err := s.previewTargetAvailable(target); err != nil {
		return c.reply(err.Error())
	}
	e := c.event
	e.Kind, e.Objective, e.Node, e.Attempt = "redirected", o.ID, a.Target.Node, a.Attempt
	e.Targets = []domainipc.PreviewTarget{target}
	e.Text = "Operator redirected the attempt to " + target.Node + "."
	e.Reply = "I ended the simulated attempt in " + a.Target.Node + " and started a new one in " + target.Node + "."
	r, err := s.commitPreviewEvent(e)
	if err == nil {
		s.schedulePreviewAssignment(r.Objective, target.Node, "start")
	}
	return r, err
}
