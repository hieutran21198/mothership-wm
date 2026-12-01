import assert from "node:assert/strict";
import { serve } from "../runner.mjs";

const fakeSdk = {
  tool: (name, description, shape, handler) => ({ name, description, shape, handler }),
  createSdkMcpServer: (config) => config,
  query({ prompt, options }) {
    let interrupt;
    const interrupted = new Promise((resolve) => { interrupt = resolve; });
    return {
      interrupt: async () => interrupt(),
      close() {},
      async *[Symbol.asyncIterator]() {
        const user = (await prompt.next()).value;
        const subject = user.message.content;
        assert.equal(user.client_composed, true);
        assert.equal(options.strictMcpConfig, true);
        assert.deepEqual(options.settingSources, []);
        const session_id = options.resume ?? "claude-native-session";
        yield { type: "system", subtype: "init", session_id };
        if (subject === "interrupt") {
          await interrupted;
          yield { type: "result", session_id, terminal_reason: "aborted_tools" };
          return;
        }
        if (subject === "auth failure") {
          yield { type: "result", session_id, is_error: true, api_error_status: 401 };
          return;
        }
        if (subject === "home") {
          assert.equal(options.model, "opus");
          assert.equal(options.effort, "high");
          assert.equal(options.settings.fastMode, true);
          assert.deepEqual(options.tools, []);
          assert.deepEqual(options.allowedTools, ["mcp__mothership__delegate"]);
          const forbidden = await options.canUseTool("Bash", {}, { signal: options.abortController.signal });
          assert.equal(forbidden.behavior, "deny");
          const tool = options.mcpServers.mothership.tools[0];
          const result = await tool.handler({ ship: "docs" }, {});
          assert.equal(result.isError, false);
          assert.equal(result.content[0].text, "delegated");
        }
        if (subject === "ship") {
          assert.equal(options.resume, "claude-native-session");
          assert.equal(options.permissionMode, "acceptEdits");
          assert.equal(options.tools, undefined);
          const reply = await options.canUseTool("Bash", { command: "pwd" }, { signal: options.abortController.signal });
          assert.deepEqual(reply, { behavior: "allow", updatedInput: { command: "pwd" } });
        }
        yield {
          type: "stream_event", session_id,
          event: { type: "content_block_delta", delta: { type: "text_delta", text: "Ready" } },
        };
        yield { type: "assistant", session_id, message: { content: [{ type: "text", text: "Ready" }] } };
        yield { type: "result", session_id, subtype: "success", result: "Ready" };
      },
    };
  },
};

const fakeZod = {
  fromJSONSchema(schema) {
    assert.deepEqual(schema, { type: "object" });
    return { shape: {}, safeParse: (data) => ({ success: true, data }) };
  },
};

await serve(process.stdin, process.stdout, fakeSdk, fakeZod, {});
