#ifndef MOTHERSHIP_MAP_DEVICES_H
#define MOTHERSHIP_MAP_DEVICES_H

#include <cairo.h>
#include <glib.h>

// Bluetooth on the Home map: sonar pings from Mothership, Nearby bubbles and
// planets for connected devices and, during a scan, disconnected paired
// devices. Planets hold still; a pulse runs on a dotted link to Mothership
// only on an event (connect, battery change). Names sit in purple glass
// tags. The state comes from the Panel's BlueZ watch. Coordinates are
// logical px; spots are kept relative to the area, so a resize keeps them.
// The clock advances only through map_devices_step, so a paused Home
// freezes every effect.

struct map_devices_rect { double x,y,width,height; };

struct map_devices_scene {
	struct map_devices_rect area;   // where bubbles and planets may sit
	double scale;                   // device and map-wide effects scale
	double mothership_scale;        // fitted Fleet size for hull decorations
	double mx,my,heading;           // Mothership centre; heading clockwise from bow-up
	const struct map_devices_rect *avoid; // ships, labels, board, card
	guint avoid_count;
	double ink[3];                  // the fleet's label colour (tags use their own ink)
};

// Read the BlueZ lists. With motion FALSE every change lands at once.
void map_devices_sync(gboolean motion);
// Give new devices a free spot. Call before stepping or painting.
void map_devices_place(const struct map_devices_scene *scene);
void map_devices_step(double dt,const struct map_devices_scene *scene);
// Motion turned off: finish every animation where it stands.
void map_devices_settle(void);
gboolean map_devices_visible(void);
// Something moves with motion: a ping, a pulse due, a pop or a burst.
gboolean map_devices_animating(void);
// Painted boxes of bubbles and planets, for the roaming ships to avoid.
guint map_devices_avoid(const struct map_devices_scene *scene,struct map_devices_rect *out,guint max);
enum map_device_hit { MAP_DEVICE_MISS, MAP_DEVICE_NEARBY, MAP_DEVICE_PLANET };
// Hit testing uses the painted body and name. Paths are owned by the map.
enum map_device_hit map_devices_hit(const struct map_devices_scene *,double x,double y,const char **path);
const char *map_devices_next_planet(const char *after,gboolean reverse);
gboolean map_devices_planet(const struct map_devices_scene *,const char *path,
	struct map_devices_rect *footprint,struct map_devices_rect *focus);
// Sonar rings centred on Mothership, innermost first; paint them under the
// parts. They span the map, so the HUD draws them as GPU borders.
struct map_devices_ring { double radius,alpha; };
guint map_devices_rings(const struct map_devices_scene *scene,gboolean motion,struct map_devices_ring *out,guint max);
// Paint parts in order, each within its bounds; an empty part has zero size.
guint map_devices_parts(const struct map_devices_scene *scene,struct map_devices_rect *bounds,guint max);
void map_devices_draw_part(cairo_t *cr,const struct map_devices_scene *scene,gboolean motion,guint part);

#endif
