#ifndef MOTHERSHIP_PANEL_H
#define MOTHERSHIP_PANEL_H
#include <stddef.h>
#include <stdint.h>

int panel_add_shell_font(const char *path);
void panel_use_shell_family(const char *family);
void *panel_theme_prepare(const char *base,const char *pack_css,const char *path);
void panel_theme_install(void *);
void panel_theme_free(void *);
void panel_theme_redraw(void);
int panel_settings_motion_ms(void);
int panel_init(void);
char *panel_saved_gtk_theme(void);
void panel_run(void);
// Transmit: open the picker for one backend request; a session started or ended.
void panel_transmit_open(unsigned serial,const char *rows);
// Muster roll board on Home; open returns a message when it cannot open.
const char *panel_muster_open(const char *text);
void panel_muster_status(const char *node,const char *status,int amber);
void panel_muster_done(const char *summary);
void panel_transmit_changed(void);
void panel_quit(void);
const char *panel_native_command(const char *name,const char *arg);
void panel_set_saved_cursor_size(int);
void panel_set_saved_dock_gap(int);
void panel_dock_gap_changed(int preferred,int effective);
void panel_set_home_guide(int);
// Load bay settings: pinned, and the quiet thresholds (0 turns one off).
void panel_set_load_bay(int pinned,double min_cpu_percent,int min_ram_mib);
void panel_set_node_preferences(int,int,int,int,int);
void panel_set_video_enabled(int);
void panel_set_default_node_enabled(int);
void panel_skip_home_intro(void);
void panel_turn_back_result(const char *);
void panel_home_notice(const char *);
void panel_prepare_notice_focus(void);
void panel_open_notice_entry(const char *,const char *,unsigned int);
void panel_set_toast_mode(int);
#include "notification-ui.h"
void panel_home_sample(int,const int *,int,double,double,double,double,int,int,int,const char *,const char *);
int panel_reactor_view(void);
void panel_reactor_sample(const char *rows);
struct panel_map_settings {
	int outer,inner,background,animation,show_fps,tray_corner,fleet_size,ship_mode,max_fps;
	char background_color[8]; // #RRGGBB
};
void panel_set_map_settings(const struct panel_map_settings *,const struct panel_map_settings *defaults,
	int max_outer,int max_inner,int min_fleet_size,int max_fleet_size);
void panel_post(const char *view, const char *message, const char *domains,
	const char *windows, const char *node, const char *mode, const char *profiles, const char *mapped_windows, int enabled, int home,int default_node,int ready,uint64_t connect_failed,uint64_t prepared_relay);
void panel_post_node_switcher(char *const *names, char *const *descriptions, const int *counts,
	size_t length, size_t current, size_t selected);
void map_hud_configure(const char *, const char *);
int wallpaper_set(const unsigned char *, size_t, int contain);
void wallpaper_show(void);
void *wallpaper_prepare(const unsigned char *,size_t);
void *wallpaper_prepare_pixels(const unsigned char *bgra,int w,int h);
void *wallpaper_ref_prepared(void *);
void wallpaper_replace_animated(void *,int contain);
void *wallpaper_hold(void);
void wallpaper_set_contain(int contain);
int panel_wallpaper_fade_ms(void);
void wallpaper_replace(void *,int contain);
void *wallpaper_prepare_mp4(const char *);
void wallpaper_replace_mp4(void *,int contain);
void wallpaper_discard_prepared(void *,int mp4);
int map_hud_set_font(const char *, double);
void *map_hud_icons_new(void);
void map_hud_icons_free(void *);
int map_hud_icon_add(void *,const char *,const unsigned char *,size_t);
void map_hud_icons_replace(void *);

int panel_default_node_enabled(void);

#endif
