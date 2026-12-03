# Carry a Node's working context

**Status:** proposed 2026-12-02, not approved, not built. Design:
[Node ship systems preview](../system/node-ship-systems-preview.html).

The desktop user needs apps opened in a Node to start in that Node's
project, with its environment and browser profile, and to see the
project's branch and state on Home, because a Node usually is one piece of
work and re-establishing its context in every new terminal is waste.

| Criterion | Observable success | Proven by |
| --- | --- | --- |
| G-CARGO-1 Start in place | A terminal opened in a Node starts in the Node's working folder with its saved environment. Files opens there. A Node without a manifest behaves as today. | [F-CARGO-1](../flows/use-node-cargo-manifest.md#f-cargo-1) |
| G-CARGO-2 Own browser | A Node with its own browser profile opens Brave, and links from its terminals, in that profile; cookies and tabs do not cross to another Node. | [F-CARGO-2](../flows/use-node-cargo-manifest.md#f-cargo-2) |
| G-CARGO-3 From a repo | Create a Node from a repository folder in one step: named after it, working folder set. A new worktree on a branch is created only on explicit request. | [F-CARGO-3](../flows/use-node-cargo-manifest.md#f-cargo-3) |
| G-CARGO-4 Telemetry | Node Detail shows branch, changed files, commits ahead and, when enabled, the last CI result. A failing CI marks the ship for attention. | [F-CARGO-4](../flows/use-node-cargo-manifest.md#f-cargo-4) |
| G-CARGO-5 Lifecycle | Rename keeps the manifest; delete removes it but never the folder, worktree or browser data without a separate confirmation. | [F-CARGO-5](../flows/use-node-cargo-manifest.md#f-cargo-5) |

The manifest describes how to start work, never membership. It is not a
secret store.
