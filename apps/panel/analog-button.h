#ifndef MOTHERSHIP_ANALOG_BUTTON_H
#define MOTHERSHIP_ANALOG_BUTTON_H
#include <gtk/gtk.h>

// Rest, hover, focus, press, on and disabled are independent from layout.
void analog_button_paint(cairo_t *,double x,double y,double w,double h,GtkStateFlags);
void analog_button_style(GtkWidget *button,int pad_x,int pad_y);
struct shell_palette;
void analog_button_palette(GtkWidget *button,const struct shell_palette *);
// A bare button has no rest tint; hover, focus, press and on still paint.
void analog_button_bare(GtkWidget *button);
void analog_button_on(GtkWidget *button,gboolean on);
void analog_button_label(GtkWidget *button,const char *label);
void analog_button_icon(GtkWidget *button,const char *name);
// Paint the amber attention corner and, for 0 <= sweep < 1, the arrival band.
void analog_button_attention(cairo_t *,double w,double h,gboolean corner,double sweep);
#endif
