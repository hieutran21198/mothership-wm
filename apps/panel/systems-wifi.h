#ifndef MOTHERSHIP_SYSTEMS_WIFI_H
#define MOTHERSHIP_SYSTEMS_WIFI_H
#include <gio/gio.h>

// NetworkManager for the Systems board's Network module and the Home map.
// Like systems-bluetooth: wifi_start()/wifi_stop() belong to the board,
// wifi_watch() keeps the session watch for the Home map, and the bus watch
// ends when neither holds it. NetworkManager owns connections and secrets;
// a new password is stored in the connection profile (system-wide).
enum wifi_state { WIFI_LOADING, WIFI_NO_SERVICE, WIFI_NO_ADAPTER, WIFI_BLOCKED, WIFI_OFF, WIFI_ON };
// Map and card phase of the network being connected, from the device state.
enum wifi_stage { WIFI_STAGE_NONE, WIFI_STAGE_ASSOCIATING, WIFI_STAGE_AUTHENTICATING, WIFI_STAGE_ADDRESS,
	WIFI_STAGE_CONNECTED, WIFI_STAGE_DISCONNECTING };
// Unknown means NetworkManager does not check; it claims nothing.
enum wifi_connectivity { WIFI_NET_UNKNOWN, WIFI_NET_NONE, WIFI_NET_PORTAL, WIFI_NET_LIMITED, WIFI_NET_FULL };
enum wifi_security { WIFI_OPEN, WIFI_OWE, WIFI_WEP, WIFI_WPA_PSK, WIFI_SAE, WIFI_ENTERPRISE };

struct wifi_network {
	char *key;          // stable id: SSID bytes in hex + "/" + security; survives access point churn
	char *ssid;         // display name (invalid UTF-8 replaced)
	char *ap_path;      // strongest access point
	char *connection;   // a saved connection profile, or NULL
	char *status;       // card/row status line, e.g. "Connected", "Saved · not connected", "Associating…"
	char *error;        // last error for this network, or NULL
	char *security_label; // "Open", "WPA2", "WPA3", "WPA2/WPA3", "Enterprise", "WEP", "Enhanced open"
	enum wifi_security security;
	enum wifi_stage stage;
	int strength;       // 0–100
	int frequency;      // MHz of the strongest access point
	int channel;
	double band;        // 2.4, 5 or 6 (GHz)
	int ap_count;
	gboolean saved,connected,busy,needs_password,supported; // supported: Panel can join it (not WEP/Enterprise)
};

void wifi_start(void (*changed)(void));
void wifi_stop(void);
// NULL ends the map's watch.
void wifi_watch(void (*changed)(void));
enum wifi_state wifi_state(void);
// The radio's own error (turning Wi-Fi on/off, scanning), or NULL.
const char *wifi_adapter_error(void);
// Named networks in reach: connected first, then saved, then by strength.
// Valid until the next change callback. hidden receives the count of
// access points without an SSID.
GPtrArray *wifi_networks(int *hidden);
const struct wifi_network *wifi_find(const char *key);
// True from a scan request until NetworkManager reports it (LastScan
// changes), at least 2 s and at most 15 s.
gboolean wifi_scanning(void);
void wifi_scan(void);
gboolean wifi_set_enabled(gboolean on);
gboolean wifi_toggling(void);
// password is NULL for open and saved networks.
void wifi_connect(const char *key,const char *password);
void wifi_disconnect(const char *key);
// Stops a pending connect.
void wifi_cancel(const char *key);
void wifi_forget(const char *key);
void wifi_clear_error(const char *key);
enum wifi_connectivity wifi_connectivity(void);
// IPv4 address of the active Wi-Fi connection, or NULL.
const char *wifi_address(void);
// Opens NetworkManager's connectivity check URI in the default browser.
void wifi_open_portal(void);
// Byte counters of the Wi-Fi interface; FALSE without one.
gboolean wifi_bytes(guint64 *rx,guint64 *tx);
#endif
