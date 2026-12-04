#ifndef MOTHERSHIP_SLASH_UI_H
#define MOTHERSHIP_SLASH_UI_H
#include <gtk/gtk.h>

GtkWidget *slash_ui_new(void (*close)(void),void (*layout_changed)(void));
void slash_ui_command_message(guint64,const char *);
void slash_ui_command_done(guint64);
void slash_ui_window_row(guint32 serial,guint64 id,const char *title,const char *app_id);
void slash_ui_window_end(guint32 serial);
void slash_ui_show(void);
void slash_ui_show_terms(const char *terms);
void slash_ui_hide(void);
void slash_ui_finish_close(void);
void slash_ui_nodes(const char *);
void slash_ui_fit(int,int);
gboolean slash_ui_composing(void);

#endif
