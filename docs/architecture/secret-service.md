# Desktop Secret Service

Status: approved. The relay is implemented. Physical login and unlock prompt
acceptance remain open.

Apps launched inside Mothership need to use the logged-in user's existing
keyring through the standard [Secret Service API](https://specifications.freedesktop.org/secret-service/latest/).
The same credential store serves native and nested sessions. The
[open native apps flow](../software-knowledges/flows/open-native-apps.md)
owns app launch and placement.

## Routing and ownership

1. The session launcher captures the original user bus address before it
   gives apps the private application bus. The native login uses the
   original runtime directory's user bus socket if the address is unset.
2. The launcher owns a Secret Service relay on the private application bus.
   Calls to `org.freedesktop.secrets` reach the provider on the original
   user bus. The relay accepts Secret Service objects and their standard
   D-Bus interfaces. File chooser, screen casting, input methods and
   notifications continue to use Mothership's services.
3. Each caller gets its own upstream connection. The relay returns
   replies, errors and directed prompt signals to that caller. It closes
   the upstream connection when the caller exits and closes all relay
   connections when the session ends. The provider retains ownership of
   collections, secrets, unlock policy and prompts. The relay keeps no
   credential files and does not log request or response values.

Apps inside the private bus gain the logged-in user's normal Secret
Service access. This is a desktop integration boundary, not a credential
sandbox. Other host bus destinations are outside the relay.

## Locked or missing provider

The parent desktop supplies the unlock UI in nested mode. A native session
publishes its Wayland socket to the user bus and systemd activation
environment so a provider's activated prompter can open on the native display.
On exit the launcher restores the previous display if it still owns the
setting. PAM handles login-keyring unlock when the login stack enables it
and the passwords match. The provider handles any remaining unlock prompts.

Without a working provider, apps receive a D-Bus error and the session
continues. An app can retry after the provider becomes available or the
user unlocks the keyring.

## Acceptance

| Scenario | Expected result |
| --- | --- |
| Ordinary app and terminal launch | From a fresh Mothership terminal, `pass-cli info` reaches the existing keyring using its inherited environment. An app can store, read and remove a disposable item using a standard Secret Service client. |
| Locked provider | Unlock and cancel both complete through the provider's prompt on the appropriate desktop. A canceled prompt leaves the collection locked. Also verify password-based native login through the actual greeter. |
| Two clients | Each app has its own Secret Service protocol session. Closing one app releases its upstream connection without affecting the other. |
| Service boundary | A host-only D-Bus name is unreachable from an app on the private bus. Mothership's file chooser and notifications still work. |
| Provider absent or lost | Mothership starts and continues running. The app receives an error and a later request can succeed when the provider returns. |
| Session exit | The relay releases its connections. The host provider and its existing credentials remain available. |
