#ifndef MOTHERSHIP_MAP_WIFI_H
#define MOTHERSHIP_MAP_WIFI_H

#include "map-devices.h"

// Wi-Fi on the Home map: a green sonar while the Panel's own scan runs, a
// beacon per named network at a random free spot with a green glass tag
// (lock, SSID, ×N, signal bars), the channel ruler, the
// relay satellite that carries a connection out and the relay beacon of the
// connected network. The state comes from the Panel's NetworkManager watch.
// Wi-Fi motion runs at 0.35x the first draft. The clock advances only
// through map_wifi_step, so a paused Home freezes every effect.

struct map_wifi_scene {
	struct map_devices_scene map;  // area, scale, Mothership, avoid (ships, labels, board, cards, devices)
	struct map_devices_rect ruler; // channel ruler strip; zero height when the frame is too short
};
enum { MAP_WIFI_RULER_PART=1 };

// Read the NetworkManager list. With motion FALSE every change lands at once.
void map_wifi_sync(gboolean motion);
// Give new beacons a free spot. Call before stepping or painting.
void map_wifi_place(const struct map_wifi_scene *scene);
void map_wifi_step(double dt,const struct map_wifi_scene *scene);
// Motion turned off: finish every animation where it stands.
void map_wifi_settle(void);
gboolean map_wifi_visible(void);
// Something moves every frame: a ping, a fade, the satellite, a ring.
gboolean map_wifi_animating(void);
// Seconds until a still frame changes (traffic is due a sample or scan
// beacons fade), or a negative value. Beacon lights hold still. Only with motion.
double map_wifi_wake(void);
// Seconds left before scan beacons fade, or a negative value. The clock
// does not run with Motion Off, so the HUD ends the wait with map_wifi_expire.
double map_wifi_fade_left(void);
void map_wifi_expire(void);
// Keep a selected unsaved network lit; NULL for none.
void map_wifi_select(const char *key);
// Painted boxes of beacons, for the roaming ships and other devices to avoid.
guint map_wifi_avoid(const struct map_wifi_scene *scene,struct map_devices_rect *out,guint max);
// Hit testing uses the painted body and label of a selectable beacon.
gboolean map_wifi_hit(const struct map_wifi_scene *scene,double x,double y,const char **key);
const char *map_wifi_next(const char *after,gboolean reverse);
gboolean map_wifi_target_available(const char *key);
gboolean map_wifi_beacon(const struct map_wifi_scene *scene,const char *key,
	struct map_devices_rect *footprint,struct map_devices_rect *focus);
// Sonar rings centred on Mothership; the HUD draws them as GPU borders.
guint map_wifi_rings(const struct map_wifi_scene *scene,gboolean motion,struct map_devices_ring *out,guint max);
// Paint parts in order, each within its bounds; an empty part has zero size.
guint map_wifi_parts(const struct map_wifi_scene *scene,struct map_devices_rect *bounds,guint max);
void map_wifi_draw_part(cairo_t *cr,const struct map_wifi_scene *scene,gboolean motion,guint part);

#endif
