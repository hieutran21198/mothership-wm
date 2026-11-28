#ifndef MOTHERSHIP_MAP_DRIFT_H
#define MOTHERSHIP_MAP_DRIFT_H

#include <glib.h>

// Free fleet motion on Home. Each ship cruises independently between random
// waypoints inside the roam area and keeps its painted box (hull, label,
// badge) clear of its neighbours. A new Node is released from Mothership
// with an ease-out; a deleted Node flies back into Mothership and vanishes.
// Coordinates are logical px. The empty name "" is Mothership.

struct map_drift_area { double x,y,width,height; };
// Painted extent around a ship centre; every field is a positive distance.
struct map_drift_box { double left,top,right,bottom; };

enum map_drift_phase { DRIFT_CRUISE, DRIFT_RELEASE, DRIFT_RETURN };

struct map_drift_pose {
	double x,y;
	double heading;     // radians clockwise from bow-up
	double scale;       // hull scale factor during release/return
	double alpha;       // hull opacity
	double label_alpha; // name and badge opacity
	double speed;       // logical px/s
	double progress;    // 0..1 through release or return
	enum map_drift_phase phase;
};

void map_drift_clear(void);
gboolean map_drift_known(const char *name);
void map_drift_place(const char *name,double x,double y);
void map_drift_release(const char *name);
void map_drift_return(const char *name);
void map_drift_set_box(const char *name,struct map_drift_box box);
// Music speeds a cruising ship up: boost multiplies its cruise (1 for none).
// A held ship ignores it and brakes as usual.
void map_drift_set_boost(const char *name,double boost);
gboolean map_drift_pose(const char *name,struct map_drift_pose *pose);
// Returning ships that left the catalog; borrowed names, free the array only.
GPtrArray *map_drift_returning(void);
// Advance dt seconds. held (NULL for none) and Mothership slow to a stop.
// Ships steer out of the avoid rectangles (x,y,width,height).
void map_drift_step(struct map_drift_area area,double dt,double speed_scale,
	const char *held,const struct map_drift_area *avoid,guint avoid_count);

#endif
