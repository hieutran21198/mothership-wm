#ifndef MOTHERSHIP_MAP_HUD_H
#define MOTHERSHIP_MAP_HUD_H
#include <gtk/gtk.h>
#include "../../internal/wayland/map-tray-frame.h"

enum { MAP_ANIMATION_OFF, MAP_ANIMATION_ON };
enum { MAP_BACKGROUND_TRANSPARENT, MAP_BACKGROUND_BLUR, MAP_BACKGROUND_COLOR };
enum { MAP_SHIPS_DOCKED, MAP_SHIPS_FREELY };

void map_hud_init(void);
gboolean map_hud_arcade_active(void);
gboolean map_hud_arcade_start(void);
void map_hud_arcade_stop(void);
void map_hud_arcade_focus(gboolean);
gboolean map_hud_arcade_key(guint,gboolean);
void map_hud_pip_home_area(int x,int y,int width,int height);
// bay_left: the Load bay's left edge, or 0; the fleet stays left of it.
void map_hud_viewport(int width,int height,int guide_height,int guide_x,int guide_width,int comms_right,int bay_left,int goal_bottom);
void map_hud_handoff(const char *from,const char *to);
void map_hud_work_clear(void);
void map_hud_work_ship(const char *name,gint64 created,const char *state);
void map_hud_work_finish(void);
// Muster marks: "name\tghost\tlabel\tamber" lines; NULL clears them.
void map_hud_muster(const char *rows);
gint64 map_hud_node_created(const char *name);
void map_hud_set_reactors(const char *rows);
gboolean map_hud_reactor(const char *name,double *cpu,double *ram);
// The installed name for an app ID, or NULL when none matches.
char *map_hud_app_name(const char *app);
// The installed icon for an app ID, or NULL when none matches.
GtkIconPaintable *map_hud_app_icon(GtkWidget *widget,const char *app,int size,int scale);
void map_hud_contact_art(cairo_t *cr,gboolean flagship,double x,double y,double width,double height);
void map_hud_select_contact(const char *name);
void map_hud_mark_contact(const char *name);
gboolean map_hud_place_contact_detail(const char *name,int width,int height,
	int left,int top,int right,int bottom,int *x,int *y);
void map_hud_tray_corner(enum map_tray_corner corner);
void map_hud_tray_visibility_handler(void (*changed)(gboolean));
gboolean map_hud_tray_overlaps_pip(struct map_frame_box box);
int map_hud_outer_margin(void);
void map_hud_settings_room(int w,int h,int *inset,int *width,int *height);
void map_hud_motion(int animation);
void map_hud_open_effect(int animation);
void map_hud_finish_effect(void);
gboolean map_hud_deselect(void);
const char *map_hud_selected(void);
const char *map_hud_shortcut(int slot);
void map_hud_restore_selection(const char *name);
gboolean map_hud_relay_begin(const char *name,void (*finish)(void));
void map_hud_relay_ack(void);
void map_hud_relay_cancel(void);
// Close the ring on the ship of the Node that Home was opened from.
void map_hud_returned_from(const char *name);
// A Node's painted ship in output coordinates; "" is Mothership. FALSE means
// it has no place on the map.
gboolean map_hud_ship(const char *name,double *x,double *y,double *radius);
// A Node's place in key order, for the side a Node switch slips to: its saved
// number, then unnumbered Nodes in map order. Default Node is 1.
unsigned map_hud_order(const char *name);
void map_hud_pause_route(void);
void map_hud_allow_route(gboolean enable);
void map_hud_press(gboolean down,double x,double y);
gboolean map_hud_window_contact(uint32_t phase,double x,double y);
void map_hud_window_hover(gboolean valid,double x,double y);
gboolean map_hud_window_cancel(void);
void map_hud_window_docked(uint64_t id,int ok);
void map_hud_home_window_closed(uint64_t id);
gboolean map_hud_device_key(guint key,GdkModifierType mods);
void map_hud_device_board_changed(void);
void map_hud_click(double x,double y,void (*connect)(const char *));
// The Node Detail Silent running button asks the shell to toggle that Node.
void map_hud_set_turn_back_handler(void (*activate)(const char *));
void map_hud_set_stealth_handler(void (*toggle)(const char *));
// Called after the selected ship changes, so the shell can show its keys.
void map_hud_set_selection_handler(void (*changed)(void));
// Cryosleep key in Detail: wake is TRUE while the Node sleeps.
void map_hud_set_cryo_handler(void (*toggle)(const char *,gboolean wake));
void map_hud_configure(const char *, const char *);
void map_hud_theme_changed(void);
void map_hud_set_preferences(int outer,int inner,int background,const char *color,int size,int mode,int max_fps);
gboolean map_hud_animation_frame(GdkFrameClock *);
int map_hud_set_font(const char *, double);
void *map_hud_icons_new(void);
void map_hud_icons_free(void *);
int map_hud_icon_add(void *,const char *,const unsigned char *,size_t);
void map_hud_icons_replace(void *);
void map_hud_update(const char *names, const char *node, const char *profile_data,
	gboolean home, gboolean visible);
void map_hud_show_fps(gboolean enabled);
void map_hud_pin_window(uint64_t id,gboolean pinned);
void map_hud_pin_reset(void);
void map_hud_pin_membership(const char *mapped_windows);
void map_hud_pin_default_changed(void);
void map_hud_pin_covered(gboolean covered);

void map_hud_notice_count(const char *,unsigned);
void map_hud_set_silent(const char *names);
// "name\tcomms\tmusic" lines for Nodes with playing audio, each 0 none,
// 1 playing or 2 muted; empty clears comms arcs and music zones.
void map_hud_set_comms(const char *lines);
// Live levels for one music Node, 0..1: sub-bass, the strength of a kick
// that just started (0 for none) and 16 bands from 50 Hz to 3.2 kHz.
void map_hud_music_levels(const char *name,double sub,double kick,const double *bands);
// Nodes whose app needs attention (a System Tray item in NeedsAttention owned
// by exactly one Node). names is NULL-terminated and replaces the whole set;
// NULL clears it. See the HUD language in center-map-ui.md.
void map_hud_node_attention(const char *const *names);
void map_hud_notice_received(const char *);

#endif
