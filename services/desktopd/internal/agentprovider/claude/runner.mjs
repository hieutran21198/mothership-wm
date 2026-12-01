import { randomUUID } from "node:crypto";
import { realpathSync } from "node:fs";
import { createInterface } from "node:readline";
import { pathToFileURL } from "node:url";

// Run one turn. Claude Code persists the session in its own format, so an idle
// session needs no worker process and another turn can resume its native ID.
export async function serve(input, output, sdk, z, env = process.env) {
  const lines = createInterface({ input, crlfDelay: Infinity });
  const send = (event) => output.write(`${JSON.stringify(event)}\n`);
  const abort = new AbortController();
  const pending = new Map();
  let running;
  let active;
  let interrupting = false;
  let finishPrompt;

  async function requestHost(event, signal = abort.signal) {
    if (signal.aborted || abort.signal.aborted || interrupting) return {};
    const id = randomUUID();
    return new Promise((resolve) => {
      const finish = (message = {}) => {
        signal.removeEventListener("abort", cancel);
        pending.delete(id);
        resolve(message);
      };
      const cancel = () => {
        send({ type: "withdraw", id });
        finish();
      };
      pending.set(id, finish);
      signal.addEventListener("abort", cancel, { once: true });
      send({ ...event, id });
    });
  }

  function interrupt() {
    if (interrupting) return;
    interrupting = true;
    for (const finish of pending.values()) finish();
    // The returned control acknowledgement is not a turn result. Wait for
    // Claude's final event to distinguish interruption from a completed turn.
    active?.interrupt().catch(() => abort.abort());
  }

  async function run(message) {
    const turnId = randomUUID();
    let sessionId;
    const report = (type, text) => send({ type, text, sessionId, turnId });
    const setSession = (id) => {
      if (!id || sessionId === id) return;
      if (sessionId || (message.sessionId && message.sessionId !== id)) {
        throw new UserError("Claude Code returned a different session ID while resuming.");
      }
      sessionId = id;
      report("session");
      report("started");
    };

    try {
      const options = makeOptions(message, sdk, z, requestHost, env, abort);
      async function* prompt() {
        // Streaming input keeps SDK control requests available during the turn.
        const finished = new Promise((resolve) => { finishPrompt = resolve; });
        yield {
          type: "user",
          uuid: turnId,
          message: { role: "user", content: message.prompt },
          parent_tool_use_id: null,
          client_composed: true,
        };
        await finished;
      }

      active = sdk.query({ prompt: prompt(), options });
      let hasTextStream = false;
      const reportedTools = new Set();
      for await (const item of active) {
        if (item.parent_tool_use_id || item.user_message_uuid && item.user_message_uuid !== turnId) continue;
        if (item.type === "system" && item.subtype === "init") {
          setSession(item.session_id);
        } else if (item.type === "stream_event") {
          setSession(item.session_id);
          const event = item.event;
          if (event.type === "message_start") hasTextStream = false;
          if (event.type === "content_block_delta" && event.delta.type === "text_delta") {
            hasTextStream = true;
            report("delta", event.delta.text);
          }
          if (event.type === "content_block_start" && event.content_block.type === "text" && event.content_block.text) {
            hasTextStream = true;
            report("delta", event.content_block.text);
          }
        } else if (item.type === "assistant" && !item.error) {
          setSession(item.session_id);
          for (const block of item.message.content) {
            if (block.type === "text" && !hasTextStream) report("delta", block.text);
            if (block.type === "tool_use" && !reportedTools.has(block.id)) {
              reportedTools.add(block.id);
              report("activity", `Claude requested ${block.name}.`);
            }
          }
        } else if (item.type === "result") {
          if (["aborted_streaming", "aborted_tools"].includes(item.terminal_reason)) {
            report("interrupted");
          } else if (item.is_error || item.subtype !== "success") {
            throw new UserError(explainResultError(item));
          } else {
            setSession(item.session_id);
            report("completed", item.result);
          }
          return;
        }
      }
      throw new UserError(interrupting
        ? "Claude Code did not confirm interruption."
        : "Claude Code closed the stream before returning a result.");
    } catch (error) {
      report("failure", error instanceof UserError ? error.message : "Claude Code could not run this turn.");
    } finally {
      for (const finish of pending.values()) finish();
      finishPrompt?.();
      active?.close();
      lines.close();
    }
  }

  lines.on("line", (line) => {
    let message;
    try {
      message = JSON.parse(line);
    } catch {
      send({ type: "failure", text: "Invalid command for the Claude Agent SDK runner." });
      lines.close();
      return;
    }
    if (message.type === "run" && !running) running = run(message);
    else if (message.type === "interrupt") interrupt();
    else if (message.type === "response") pending.get(message.id)?.(message);
  });
  await new Promise((resolve) => lines.once("close", resolve));
  if (running) {
    // readline also closes when the parent exits or closes its pipe.
    abort.abort();
    await running;
  }
}

class UserError extends Error {}

function cliOptions(env, abortController) {
  return {
    ...(env.MOTHERSHIP_CLAUDE_EXECUTABLE
      ? { pathToClaudeCodeExecutable: env.MOTHERSHIP_CLAUDE_EXECUTABLE } : {}),
    env,
    abortController,
    settingSources: [],
    strictMcpConfig: true,
  };
}

async function modelCatalog(sdk, env) {
  const abortController = new AbortController();
  let closeInput;
  const inputClosed = new Promise((resolve) => { closeInput = resolve; });
  // Keep the control channel open without ever yielding a user message.
  async function* input() { await inputClosed; }
  const control = sdk.query({
    prompt: input(),
    options: { ...cliOptions(env, abortController), persistSession: false, tools: [] },
  });
  try {
    const models = await control.supportedModels();
    return models.filter(({ value }) => value).map(({ value, displayName, supportedEffortLevels }) => ({
      id: value,
      label: displayName || value,
      efforts: supportedEffortLevels,
      default: value === "default",
    }));
  } finally {
    closeInput();
    control.close();
  }
}

function makeOptions(request, sdk, z, requestHost, env, abortController) {
  const scoped = Array.isArray(request.tools);
  const mode = request.mode || "default";
  if (!["default", "acceptEdits", "plan", "dontAsk", "auto"].includes(mode)) {
    throw new UserError(`Unsupported Claude Code permission mode: ${mode}.`);
  }
  if (request.speed && !["fast", "normal", "standard"].includes(request.speed)) {
    throw new UserError(`Unsupported Claude Code speed: ${request.speed}.`);
  }
  const options = {
    ...cliOptions(env, abortController),
    cwd: request.workspace,
    ...(request.sessionId ? { resume: request.sessionId } : {}),
    ...(request.model ? { model: request.model } : {}),
    ...(request.effort ? { effort: request.effort } : {}),
    ...(request.speed ? { settings: { fastMode: request.speed === "fast" } } : {}),
    includePartialMessages: true,
    permissionMode: scoped ? "default" : mode,
    systemPrompt: { type: "preset", preset: "claude_code", append: request.instructions, snapshot: false },
    canUseTool: async (name, input, { signal }) => {
      // Home uses only its allowlisted MCP tools. Every invocation still
      // crosses the desktopd boundary for scope and permission validation.
      if (scoped) return deny("Only Mothership tools are available in this session.");
      if (name === "AskUserQuestion") {
        return deny("Ask the operator a question in the conversation.");
      }
      const summary = `${name}\n${JSON.stringify(input) || ""}`;
      if (Buffer.byteLength(summary) > 700) return deny("Tool input is too large to review here.");
      const reply = await requestHost({ type: "approval", text: summary }, signal);
      return reply.allow ? { behavior: "allow", updatedInput: input } : deny("The operator did not approve this tool call.");
    },
  };
  if (scoped) {
    options.tools = [];
    if (request.tools.length) {
      options.allowedTools = request.tools.map(({ Name }) => `mcp__mothership__${Name}`);
      options.mcpServers = { mothership: createMothershipServer(request.tools, sdk, z, requestHost) };
    }
  }
  return options;
}

function deny(message) {
  return { behavior: "deny", message };
}

function createMothershipServer(definitions, sdk, z, requestHost) {
  const tools = definitions.map(({ Name, Description, InputSchema }) => {
    const input = z.fromJSONSchema(InputSchema);
    if (!input.shape) throw new UserError(`Mothership tool ${Name} requires an object input schema.`);
    return sdk.tool(Name, Description, input.shape, async (args, extra) => {
      const parsed = input.safeParse(args);
      if (!parsed.success) return toolResult("Invalid arguments for this Mothership tool.", true);
      const reply = await requestHost({ type: "tool", name: Name, input: parsed.data }, extra?.signal);
      return toolResult(reply.text ?? "Mothership tool call was interrupted.", reply.error !== false);
    }, { alwaysLoad: true });
  });
  return sdk.createSdkMcpServer({ name: "mothership", tools, alwaysLoad: true });
}

function toolResult(text, isError) {
  return { content: [{ type: "text", text }], isError };
}

function explainResultError(item) {
  if (item.api_error_status === 401) return "Claude credentials were rejected.";
  if (item.api_error_status === 403) return "Claude refused access to this model or account.";
  if (item.api_error_status === 429) return "Claude is rate limited. Review the selected account before retrying.";
  if (item.startup_failure_reason === "session_not_found") return "Claude Code could not find the session to resume.";
  const reason = item.startup_failure_reason || item.terminal_reason || item.subtype;
  const safeReason = typeof reason === "string" && /^[a-z_]{1,50}$/.test(reason) ? ` (${reason})` : "";
  // Provider stderr and error payloads can include credentials or headers.
  return `Claude Code could not complete this turn${safeReason}.`;
}

if (process.argv[1] && import.meta.url === pathToFileURL(realpathSync(process.argv[1])).href) {
  try {
    const sdk = await import("@anthropic-ai/claude-agent-sdk/core");
    if (process.argv[2] === "--models") {
      process.stdout.write(`${JSON.stringify(await modelCatalog(sdk, process.env))}\n`);
    } else {
      const { z } = await import("zod");
      await serve(process.stdin, process.stdout, sdk, z);
    }
  } catch {
    process.stdout.write(`${JSON.stringify({ type: "failure", text: "Claude Agent SDK runner could not start. Check Node.js and the optional local dependencies." })}\n`);
    process.exitCode = 1;
  }
}
