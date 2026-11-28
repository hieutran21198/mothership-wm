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
A uniquely matched new window joins the Node that requested it. A
new window takes keyboard focus the first time it appears in the shown
view; one that lands in a hidden Node or Inbox does not. A
launch marker follows a new process through wrappers, even when it
detaches. Never move an older window or match by app name alone. An
existing instance that does not carry the marker needs an explicit
adapter, or its new window stays in Default / Inbox. Home
launches bring the Default Node forward when enabled.
