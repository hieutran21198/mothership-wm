# Installed app launch

Slash lists installed apps. Slash and Node loadouts share the same launch policy.

Do not activate apps through the host D-Bus session. In nested mode,
the supported standalone paths are Ghostty, COSMIC Terminal, COSMIC Files, Ark, Brave
and btop.
They use fixed commands against the nested Wayland socket, not the
desktop entry's activation or arguments. Ghostty explicitly disables
single-instance, including on systems where its `.desktop` opts into
D-Bus. Ark uses Qt Wayland. Brave opens a blank tab with Wayland and a
private profile under the current nested session runtime, which is
removed when that session ends; it does not reuse the host profile or
disable Chromium sandboxing. In Mothership Dev (native), Mothership is the
user's desktop, so Brave uses its normal profile and keeps it across
sessions. It still gets only the private app bus, not the host keyring. btop is the fixed command launched inside
a separate nested Ghostty terminal. Other entries name the unavailable app
without trying the host. The WM is the source for whether a new window
mapped; a child exiting is not a successful launch.
In Mothership Dev (native), visible desktop entries with standalone
graphical `Exec` commands may also launch through GIO. Use the current
Mothership display and the private notification bus. Do not use this
fallback for terminal entries or entries that request D-Bus activation.
X11-only apps still require XWayland, which the native session does not
provide. This launch environment does not isolate app files or profiles.

A shell launch uses the Node or Home that requested it. The Panel matches
the new window by launch marker or the Brave profile adapter. A loadout
can populate a hidden Node while the user continues working elsewhere.

For other new independent windows, the Panel looks for a mapped window of
the closest ancestor process. When its windows agree on a Node, the child
joins that Node. Without a unique source, the window uses the acknowledged
view at first map. A named Node receives it through desktopd's assignment
command. Home leaves it in Inbox. If the Node is full, the window remains
available in Inbox and the current view stays selected.

Mothership-launched terminals provide a session-local `BROWSER` command
for HTTP(S) requests. The Shell captures the Node of the terminal
making the request and opens a new Brave window using the session's usual
Brave profile. The WM matches the one-use activation token to the new
window; the destination stays fixed if the selected view changes.

Only a newly catalogued window receives this placement. Existing windows
keep their assignments across remaps and Panel reconnects. The WM gives
a new window keyboard focus when it first appears in the shown Node.
