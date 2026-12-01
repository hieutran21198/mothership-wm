# Claude Agent SDK transport

The optional Claude provider runs one Agent SDK query for each requested turn.
The SDK launches the official Claude Code executable, stores the conversation
in its native format, and resumes it with the same opaque session ID and
workspace. An idle session has no worker process.

## Local setup

With Node.js and a current Anthropic-published `claude` executable on `PATH`,
install the pinned JavaScript packages in this directory.

```sh
npm ci --omit=optional
```

Use `npm ci` to install the SDK's bundled executable instead when `claude`
is unavailable on `PATH`. `MOTHERSHIP_CLAUDE_EXECUTABLE` can name an absolute
path to a specific installation. Set `MOTHERSHIP_CLAUDE_AGENT_SDK_RUNNER` to
the absolute path to `runner.mjs` when enabling the provider in desktopd.

Launch Mothership with an existing `ANTHROPIC_API_KEY` from Claude Console, or
configure a supported cloud provider and inherit its standard credential
environment. The Claude provider checks setup locally. The integration does
not read credentials into Mothership's settings, session events or journal.
Anthropic directs third-party SDK apps to API or cloud authentication. Max,
Ultra and eligible Team subscribers can claim their included Claude Platform
credits in Console and use them with an API key. [SDK quickstart](https://code.claude.com/docs/en/agent-sdk/quickstart) · [Anthropic authentication policy](https://code.claude.com/docs/en/legal-and-compliance#authentication-and-credential-use) · [Claude Platform credits](https://platform.claude.com/docs/en/about-claude/api-credits-for-subscribers)

Claude SDK session files default to `mothership/claude-sdk` under the user's
configuration directory. `MOTHERSHIP_CLAUDE_CONFIG_DIR` can supply a separate
absolute path. Keep it stable to resume the same sessions after restarting.

## Scope and controls

Home exposes only the registered desktopd commands through an in-process SDK
MCP server. Native built-in tools are available to child ship sessions in the
assigned project with the selected Claude permission mode. The SDK invokes the
operator for requests which need confirmation in that mode. An interrupt first
uses the SDK control request, then waits for Claude's turn outcome.

The adapter passes model and effort to the SDK. The mode names are `default`,
`acceptEdits`, `plan`, `dontAsk`, and `auto`. `fast` enables Claude's native fast
mode when the account and model support it. The model selector reads the SDK's
supported models and their advertised effort levels without submitting a prompt.
The SDK does not report a default effort value, so Default delegates that
choice to Claude Code. [Agent SDK TypeScript reference](https://code.claude.com/docs/en/agent-sdk/typescript#modelinfo)
