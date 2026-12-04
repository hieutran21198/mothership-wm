# desktopd

A local Go service that owns live Window-to-Domain assignments and resolves
[FocusDomain](../../docs/software-knowledges/flows/focus-domain.md). The WM
owns visibility and the human seat’s focus. Live membership, layout and focus remain session-only. Node names,
descriptions, timestamps and assigned Node shortcut slots are stored as private records in
`$XDG_STATE_HOME/mothership-wm/nodes` (default `~/.local/state/mothership-wm/nodes`).
Set a disposable absolute `XDG_STATE_HOME` when testing.

- `cmd/desktopd`: process composition.
- `internal/app`: Domain commands and WM session lifecycle.
- `internal/domain`: assignment rules and state.
- `internal/app/agents.go`, `agent_policy.go`: [agent](../../docs/software-knowledges/artifacts/agent.md)
  sessions, requests and the command policy.
- `internal/adapter/unixapi`: private Unix socket and CLI transport.
- `internal/adapter/tray`: event-driven StatusNotifier host and DBusMenu
  routing on the [private session app bus](../../docs/software-knowledges/flows/use-system-tray.md).

## Run

From the repository root, build the two binaries. The `wm-native` profile
includes GIO for the tray adapter (`-tags tray`); plain Go tests do not
require it. The supervised `mothership` launch starts the app bus; running
these two binaries alone does not enable the tray.

```sh
devenv shell --profile wm-native -- task wm:build desktopd:build
```

In one terminal, run `bin/mothership-desktopd serve`. In another terminal in
the same COSMIC session, run `bin/mothership-wm --desktopd`. The WM prints
the dedicated child socket. Start disposable native clients using that socket
as described in the [WM README](../../apps/wm/README.md#manual-acceptance).
Do not set the nested socket for the whole desktop.

From the repo root in another terminal, create Domains, read the current
session and Window IDs, assign explicitly, and select a view:

```sh
bin/mothership-desktopd create A "Backend Platform"
bin/mothership-desktopd create B
bin/mothership-desktopd list
bin/mothership-desktopd assign SESSION WINDOW_ID A
bin/mothership-desktopd assign SESSION OTHER_WINDOW_ID B
bin/mothership-desktopd focus A
bin/mothership-desktopd home
```

Replace the uppercase values with the IDs shown in `list`. Use Ctrl+C in
each process’s terminal to stop it. No daemon is installed to run at login.

Other local clients use the [desktopd JSON socket contract](../../docs/architecture/desktopd-client-ipc.md).

## Home Comms

Home Comms is included in the ordinary Mothership launcher. Build and
select a candidate as described in [Use Mothership Dev](../../docs/software-knowledges/flows/use-native-dev-session.md#register-and-use-the-dev-login).
The same chat is available when starting a candidate in nested mode.

A new profile stores the conversation in
`$XDG_STATE_HOME/mothership-wm/home-comms` (default
`~/.local/state/mothership-wm/home-comms`). For a candidate in the same
checkout, the default user state also reuses an existing
`bin/command-center-providers` profile in place. Set
`MOTHERSHIP_COORDINATOR_PROFILE` to the absolute path of an existing custom
provider review profile to reopen it from the regular launcher. One running
session can write a chat profile at a time. A second session can use a
different profile.

Press **C** on Home. Use the provider control in Comms to switch providers
between Home turns. Both providers keep their own resumable conversation.
The first turn with a new provider receives a short brief from the visible
Home conversation. Switching back restores that provider's native session
and supplies a brief of any intervening conversation. Each running ship
keeps its original provider and workspace. Open **Options** next to the
provider dropdown to select a model and its reasoning effort. The dropdowns
read the provider catalogue and allow custom entries for models or efforts
the catalogue does not list. Use the default choice to let the runtime decide.
Mode and speed use the provider's own settings and supported values.

Home can read the live desktop and request desktop commands directly from
Comms. Try “What windows are open?” or “Open Brave on Home.” Comms shows
the exact requested change with **Allow** and **Deny**. Desktop commands
need no ship workspace. See [Use the desktop from Comms](../../docs/software-knowledges/flows/work-with-agents.md#use-the-desktop-from-comms).

- **Codex:** Install Codex CLI 0.172.0 or compatible, and sign in with
  `codex login`. The launcher uses the current account and passes any
  configured `CODEX_HOME` to Codex App Server. `MOTHERSHIP_CODEX_APP_SERVER` can select a different
  installed executable. See [Codex App Server](https://github.com/openai/codex/tree/main/codex-rs/app-server)
  and [Codex authentication](https://developers.openai.com/codex/auth).
- **Claude:** The candidate contains the pinned SDK runner. If the
  optional dependencies were installed in the checkout, the build copies
  them too. To add the dependencies to a built candidate, run
  `npm ci --prefix /absolute/candidate/agentproviders/claude`.
  Supply a Console API key or authorized cloud provider credentials
  through the launch environment. The runner uses an isolated SDK
  profile and the installed Claude Code executable when available.
  See the [Claude adapter README](internal/agentprovider/claude/README.md)
  and [Anthropic credential policy](https://code.claude.com/docs/en/legal-and-compliance#authentication-and-credential-use).
  Starting a turn can consume usage on the configured account.

For delegation, set `MOTHERSHIP_COORDINATOR_WORKSPACES` to the absolute
path of a local JSON file with explicit Node bindings. Prepare separate
directories or worktrees before launch. For example:

```json
{
  "Docs": {"workspace": "/absolute/path/to/docs-worktree"},
  "Research": {"workspace": "/absolute/path/to/research-worktree", "provider": "claude"}
}
```

An omitted `provider` uses the current Home provider at dispatch. Create
the matching Nodes in Mothership, or ask the agent to create a
named Node for a preconfigured workspace. No repo discovery or checkout
happens automatically. Try an ordinary question, then ask Mothership to
delegate specific work to two configured ships. Select a delegated row on
the left or the corresponding ship on the map to inspect that attempt,
respond to an approval, stop work, or retry a failed attempt. Close Comms
to restore the full fleet.

The Map also tracks work by goal. Open a goal and its participating Node
to inspect the report behind a handoff. In Comms, choose whether Home
should finish on verified delivery or wait for your review, or let the
agent choose when delegating. Return feedback or answer a blocked goal
from that goal’s current report. Each response addresses a specific version.

Ships can return one `Artifact: relative/path` line per file in the result.
desktopd records up to three regular files inside the configured workspace.
Text has a bounded excerpt and SHA-256 digest. Binary files have a digest.
Choose **Open returned file** in the task Detail to read the full text or
inspect a PNG or JPEG. Panel verifies the recorded digest against the original
workspace before displaying the bytes. If the file changed or disappeared,
the captured excerpt and digest remain available. The 4 MiB size limit
and missing files appear as evidence limitations.
The simulated review profile includes a repeatable example. Send
“Draft the release announcement” with Docs and Ops available, follow the
handoff on the Map, then answer the question about the release date.

The profile stores visible messages, task results and opaque session
references. Provider runtimes keep full transcripts and credentials.
Availability in the selector describes local setup. It does not assert
account entitlement, credentials validity, or model access. Keep the
same provider account and native profile for a journal when resuming.
Use a separate chat profile and separate native provider profile when
changing accounts.

## Review provider-backed Home

The review tasks remain available for isolated testing.
`task mothership:review-coordinator-providers CANDIDATE=/absolute/candidate`
runs with real provider configuration in a private nested profile.
`task mothership:review-coordinator CANDIDATE=/absolute/candidate` runs
the deterministic scenario without provider usage. Both accept
`PROFILE=/absolute/review/profile`.
