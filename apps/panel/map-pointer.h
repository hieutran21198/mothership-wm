#ifndef MOTHERSHIP_PANEL_MAP_POINTER_H
#define MOTHERSHIP_PANEL_MAP_POINTER_H
#include <gtk/gtk.h>
void map_pointer_init(GtkWindow *window);
void map_pointer_fleet_enabled(gboolean enabled,int margin);
gboolean map_pointer_comms_supported(void);
void map_pointer_comms_map(gboolean enabled);
void map_pointer_aim_enabled(gboolean);
void map_pointer_video_frost(gboolean,int margin);
void map_pointer_video_frost_tray(int corner);
enum { SCENE_GLASS_SLASH, SCENE_GLASS_LOG, SCENE_GLASS_SLASH_PROMPT, SCENE_GLASS_COUNT };
void map_pointer_scene_glass(unsigned slot,int x,int y,int w,int h,unsigned alpha);
void panel_home_tap(void);
void panel_home_hover(int valid,double x,double y);
void map_pointer_set_home_preview(uint64_t id,int x,int y,int w,int h);
gboolean map_pointer_home_close_available(void);
gboolean map_pointer_close_home_window(uint64_t id);
gboolean map_pointer_card_menu(uint64_t id);
gboolean map_pointer_close_node_window(uint64_t id);
gboolean map_pointer_set_window_pin(uint64_t id,gboolean pinned);
void panel_card_menu(uint64_t id,int x,int y,int w,int h,gboolean pinned,const char *title,const char *app_id);
gboolean map_pointer_mark_window_attention(uint64_t id);
void map_pointer_attention_quiet(gboolean quiet);
void panel_window_attention(uint64_t id,gboolean marked);
void panel_window_overflow_attention(uint32_t count,gboolean pulse);
void panel_window_attention_reset(void);
void panel_node_slash(void);
void panel_node_comms(void);
void panel_node_help(void);
void panel_node_notifications(void);
void panel_node_save_loadout(void);
void panel_open_node_settings(void);
void panel_map_weapon(gboolean plasma,gboolean pressed);
void panel_map_aim(gboolean,double,double);
void panel_map_click(double x,double y);
void panel_map_contact(uint32_t phase,double x,double y);
void panel_node_strip(int x,int y,int w,int h,gboolean motion);
void panel_view_motion(gboolean enabled);
void panel_view_anchor(gboolean home,double x,double y,double radius,unsigned order);
void panel_node_strip_pointer(double x,gboolean focus);

gboolean panel_request_window_picker(void);
void panel_pick_window(uint32_t serial,uint64_t id);
void panel_set_picker_scale(int percent);
// Resting height of Node tray cards. An older WM draws only the default.
void panel_set_preview_height(int height);
gboolean map_pointer_preview_height_supported(void);
// Show windows of one app as tabs in one frame. Kept for a later connection.
void map_pointer_group_by_app(gboolean on);
gboolean map_pointer_group_by_app_supported(void);
// Whether the scales of a shared frame show all its windows or the focused one.
// Kept for a later connection.
void map_pointer_frame_load_total(gboolean on);
void map_pointer_set_window_icon(uint64_t id,int fd,uint32_t size);
// The app's own name for its window frame; NULL when the app is unknown.
void map_pointer_set_window_name(uint64_t id,const char *name);
// What a window's frame points out: lit load ticks (0-10, 0 hides a scale),
// MOTHERSHIP_MAP_POINTER_V1_WINDOW_FLAG_* bits and one short note or "". False
// when the compositor cannot take it now.
gboolean map_pointer_window_status_available(void);
gboolean map_pointer_set_window_status(uint64_t id,uint32_t cpu,uint32_t ram,uint32_t flags,const char *note);
// The load of all windows in this window's frame; no LOAD flag, no total.
gboolean map_pointer_window_total_available(void);
void map_pointer_set_window_total(uint64_t id,uint32_t cpu,uint32_t ram,uint32_t flags);
void map_pointer_refresh_window_icons(void);
void map_pointer_set_cursor_size(int);
gboolean map_pointer_dock_gap_available(void);
void map_pointer_apply_dock_gap(int);
void panel_place_window_preview(uint32_t serial,uint64_t id,int x,int y,int width,int height);
void panel_node_number(uint32_t slot);
void panel_node_move(uint32_t slot,uint64_t id);
void panel_pin_activate(uint64_t id);
void panel_pin_stack_added(uint64_t id,const char *title,const char *app_id);
enum { MAP_PIN_TILE_LIMIT=96 };
struct map_pin_tile { uint64_t id; int x,y,w,h; };
void map_pointer_pip_home_cover(bool covered);
void map_pointer_set_pin_layout(const struct map_pin_tile *tiles,size_t count,int width,int height);
void panel_beam(uint32_t phase,uint64_t id,int x,int y);
gboolean panel_request_window_list(uint32_t serial);
gboolean panel_window_actions_available(void);
gboolean panel_request_window_action(uint32_t serial,uint64_t id,const char *action);
void panel_node_switch_step(int32_t direction);
void panel_node_switch_finish(uint32_t commit);
void panel_window_count(uint32_t count);
void panel_window_overflow(uint32_t count);
void panel_picker_begin(uint32_t serial,gboolean keyboard);
void panel_picker_row(uint64_t id,const char *title,const char *app_id);
void panel_picker_highlight(uint32_t serial,uint64_t id);
void panel_picker_end(uint32_t serial);
void panel_display_query(void);
gboolean panel_display_apply(int w,int h,int hz,int scale);
gboolean map_pointer_theme_available(void);
gboolean map_pointer_set_shell_theme(uint32_t serial,const char *selection);
void map_pointer_screenshot_begin(void);
void map_pointer_screenshot_cancel(void);
void map_pointer_screenshot_window(uint32_t hi,uint32_t lo);
gboolean map_pointer_float_rules_available(void);
void map_pointer_float_rules_begin(void);
void map_pointer_float_rule(const char *app,uint32_t condition,const char *text);
void map_pointer_float_rules_commit(void);
gboolean map_pointer_window_rule_pick(uint32_t serial);
void map_pointer_window_rule_pick_cancel(void);
gboolean map_pointer_float_window(uint32_t serial,uint64_t id);
gboolean map_pointer_media_available(void);
void map_pointer_set_window_media(uint64_t id,uint32_t state,uint32_t caps,const char *title,const char *artist,
	uint32_t position_ms,uint32_t length_ms);
// A negative fd or zero size clears the artwork.
void map_pointer_set_window_media_art(uint64_t id,int fd,uint32_t width,uint32_t height);
void map_pointer_set_window_media_levels(uint64_t id,const uint8_t *levels,size_t count);
void map_pointer_set_window_media_volume(uint64_t id,uint32_t percent,gboolean muted);
#endif
