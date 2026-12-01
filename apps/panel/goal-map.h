#ifndef MOTHERSHIP_GOAL_MAP_H
#define MOTHERSHIP_GOAL_MAP_H
#include <gtk/gtk.h>

void panelGoalMapContact(char *name);
void goal_map_init(GtkOverlay *,void (*layout)(void));
GtkWidget *goal_map_widget(void);
int goal_map_layout(gboolean visible,int x,int y,int right,int bottom);
void goal_map_begin(const char *title,const char *status,const char *list_label,gboolean attention,gboolean expanded);
void goal_map_row(const char *label,const char *action,const char *value);
void goal_map_finish(void);
gboolean goal_map_focus(void);
gboolean goal_map_has_focus(void);
gboolean goal_map_escape(void);
#endif
