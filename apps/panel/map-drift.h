#ifndef MOTHERSHIP_MAP_DRIFT_H
#define MOTHERSHIP_MAP_DRIFT_H

#include <glib.h>

// Free fleet motion on Home. Each ship cruises independently between random
// waypoints inside the roam area and keeps its painted box (hull, label,
// badge) clear of its neighbours. A new Node jumps in at the nearest top,
// left or right edge and glides to a free spot; a deleted Node flies to the
// nearest such edge and jumps out. Mothership is the flagship, not a hangar.
// Coordinates are logical px. The empty name "" is Mothership.

struct map_drift_area { double x,y,width,height; };

// A window icon entering its destination ship (1.25 s cubic ease-in-out,
// shrinking and fading at the end).
#define MAP_DRIFT_RETURN_SECONDS 1.25
struct map_drift_return_frame { double travel,scale,alpha; };
struct map_drift_return_frame map_drift_return_frame(double progress);
// Summon and dismiss timing (seconds). The streak plays once at each jump
// point; the comms pulse leaves Mothership once per event.
#define MAP_DRIFT_SUMMON_SECONDS 1.9
#define MAP_DRIFT_DISMISS_SECONDS 1.7
#define MAP_DRIFT_STREAK_SECONDS .6
#define MAP_DRIFT_PULSE_SECONDS .9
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
	double progress;    // 0..1 through release (summon) or return (dismiss)
	enum map_drift_phase phase;
	double thrust;      // engine thrust 0..1 while summoned or dismissed
	// Jump streak at the edge point, progress 0..1 while it shows, else -1.
	// (edge_dx, edge_dy) points into the map.
	double streak,edge_x,edge_y,edge_dx,edge_dy;
	double pulse;       // Mothership's comms pulse toward this ship, 0..1 or -1
};

void map_drift_clear(void);
void map_drift_set_docked(gboolean docked,gboolean animate);
gboolean map_drift_settling(void);
double map_drift_engine_level(void);
void map_drift_fit(struct map_drift_area area);
void map_drift_place_free(const char *name,struct map_drift_area area);
void map_drift_remove(const char *name);
gboolean map_drift_known(const char *name);
void map_drift_place(const char *name,double x,double y);
void map_drift_release(const char *name);
void map_drift_return(const char *name);
void map_drift_set_box(const char *name,struct map_drift_box box);
// Music speeds a cruising ship up: boost multiplies its cruise (1 for none).
// A held ship ignores it and brakes as usual.
void map_drift_set_boost(const char *name,double boost);
// A ship in Cryosleep brakes like a held ship and stays still until released.
void map_drift_set_stasis(const char *name,gboolean stasis);
gboolean map_drift_pose(const char *name,struct map_drift_pose *pose);
// Returning ships that left the catalog; borrowed names, free the array only.
GPtrArray *map_drift_returning(void);
// Advance dt seconds. The selected ship and Mothership slow to a stop.
// A window grab brakes the entire fleet while local effects keep advancing.
// Ships steer out of the avoid rectangles (x,y,width,height).
void map_drift_step(struct map_drift_area area,double dt,double speed_scale,
	const char *held,gboolean window_grab,const struct map_drift_area *avoid,guint avoid_count);

#endif
