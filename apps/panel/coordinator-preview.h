#ifndef MOTHERSHIP_COORDINATOR_PREVIEW_H
#define MOTHERSHIP_COORDINATOR_PREVIEW_H

#include <gtk/gtk.h>

void coordinator_preview_init(GtkOverlay *root, void (*close)(void), void (*open)(void), void (*region)(void));
void coordinator_preview_layout(int width, int height, int x, int y, int map_right, int map_bottom, gboolean split);
int coordinator_preview_reserved(void);
void coordinator_preview_position_detail(const char *node);
GtkWidget *coordinator_preview_widget(void);
GtkWidget *coordinator_preview_detail_widget(void);
GtkWidget *coordinator_preview_opener_widget(void);
void coordinator_preview_opener(gboolean visible);
void coordinator_preview_detail(const char *title, const char *status, gboolean compact, gboolean attention);
void coordinator_preview_left(void);
void coordinator_preview_delegations(gboolean show);
void coordinator_preview_provider(const char *label, gboolean selectable, gboolean busy, gboolean real, gboolean options);
void coordinator_preview_provider_options(gboolean show);
gboolean coordinator_preview_close_choice(void);
void coordinator_preview_catalog_begin(void);
void coordinator_preview_catalog_model(const char *id, const char *label, const char *efforts, const char *default_effort, gboolean is_default);
void coordinator_preview_catalog_status(const char *text);
void coordinator_preview_catalog_finish(void);
void coordinator_preview_settings(gboolean show, gboolean reset, const char *model, const char *effort,
	const char *mode, const char *speed);
gboolean coordinator_preview_visible(void);
gboolean coordinator_preview_show(const char *prefill);
gboolean coordinator_preview_hide(void);
gboolean coordinator_preview_composing(void);

void coordinator_preview_begin(const char *scope, gboolean home, gboolean follow_thread);
void coordinator_preview_message(const char *sender,const char *time,const char *text,const char *style);
void coordinator_preview_line(const char *text, const char *style);
void coordinator_preview_composer(const char *mode);
void coordinator_preview_clear_entry(const char *submitted);
void coordinator_preview_restore_entry(const char *submitted);
void coordinator_preview_set_entry(const char *text);
void coordinator_preview_actions(void);
void coordinator_preview_button(const char *text, const char *action, const char *value);
void coordinator_preview_finish(gboolean transfer_focus);

void panelCoordinatorMapSelected(char *name);
void panel_coordinator_select(const char *name);

#endif
