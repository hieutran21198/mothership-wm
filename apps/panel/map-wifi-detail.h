#ifndef MOTHERSHIP_MAP_WIFI_DETAIL_H
#define MOTHERSHIP_MAP_WIFI_DETAIL_H

#include "map-profile.h"
#include "map-devices.h"
#include "systems-wifi.h"

// The Wi-Fi network card on Home, shaped like the Bluetooth planet card.
enum wifi_control {
	WIFI_NO_CONTROL, WIFI_CLOSE, WIFI_FIELD, WIFI_SHOW, WIFI_PRIMARY, WIFI_PORTAL, WIFI_FORGET,
	WIFI_CANCEL, WIFI_REMOVE, WIFI_CONTROL_COUNT
};

// What the card shows besides the network: the password field and the live
// traffic of the connected network (bytes/s; negative while unknown).
struct wifi_detail_state {
	gboolean field_open,reveal,confirming;
	const char *password;
	double rx,tx;
};

// A control is present when its rectangle has a width.
struct wifi_detail_layout {
	struct profile_rect card,confirmation,scrim;
	struct profile_rect controls[WIFI_CONTROL_COUNT];
};

gboolean wifi_detail_connecting(const struct wifi_network *);
// Present and enabled.
gboolean wifi_detail_enabled(const struct wifi_detail_layout *,const struct wifi_network *,enum wifi_control);
gboolean wifi_detail_layout(struct wifi_detail_layout *,struct profile_rect safe,
	struct map_devices_rect beacon,const GArray *obstacles,const struct wifi_network *,const struct wifi_detail_state *);
void wifi_detail_snapshot(GtkSnapshot *,const struct wifi_detail_layout *,const struct wifi_network *,
	const struct wifi_detail_state *,enum wifi_control focused,enum wifi_control pressed);

#endif
