#ifndef MOTHERSHIP_MAP_DEVICE_DETAIL_H
#define MOTHERSHIP_MAP_DEVICE_DETAIL_H

#include "map-profile.h"
#include "map-devices.h"
#include "systems-bluetooth.h"

enum device_control {
	DEVICE_NO_CONTROL, DEVICE_CLOSE, DEVICE_CONNECTION, DEVICE_FORGET,
	DEVICE_CANCEL, DEVICE_REMOVE, DEVICE_CONTROL_COUNT
};

struct device_detail_layout {
	struct profile_rect card,confirmation,scrim;
	struct profile_rect controls[DEVICE_CONTROL_COUNT];
};

gboolean device_detail_layout(struct device_detail_layout *,struct profile_rect safe,
	struct map_devices_rect planet,const GArray *obstacles,const struct bt_device *,gboolean confirming);
void device_detail_snapshot(GtkSnapshot *,const struct device_detail_layout *,const struct bt_device *,
	enum device_control focused,enum device_control pressed);
void device_detail_focus(GtkSnapshot *,struct map_devices_rect);

#endif
