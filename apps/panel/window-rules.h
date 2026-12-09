#ifndef MOTHERSHIP_WINDOW_RULES_H
#define MOTHERSHIP_WINDOW_RULES_H
#include <gtk/gtk.h>
#include <stdint.h>
// close(saved): Cancel or Esc returns to the Settings it came from; Save
// closes Settings. conceal hides the owning popup while the WM picks.
GtkWidget *window_rules_new(gboolean node,void (*close)(gboolean saved),void (*conceal)(gboolean hidden));
void window_rules_open(GtkWidget *board);
gboolean window_rules_escape(void);
void window_rules_clear(void);
void window_rules_add(const char *app,int condition,const char *text);
void window_rules_loaded(void);
void window_rules_push(void);
void window_rules_disconnected(void);
void window_rules_pick_result(uint32_t serial,uint32_t status,uint64_t id,const char *app,const char *title);
#endif
