#ifndef MOTHERSHIP_SETTINGS_CONTROLS_H
#define MOTHERSHIP_SETTINGS_CONTROLS_H

#include <gtk/gtk.h>

// Mechanical controls for Home Panel Settings, drawn from the pack palette.
// See docs/software-knowledges/system/home-panel.md#home-panel-settings.

// A machined scale that moves value's adjustment. A logarithmic scale keeps
// small values usable across a wide range.
GtkWidget *settings_scale_new(GtkSpinButton *value,gboolean logarithmic,
	const char *name);
// The spin button's digits and unit in one recessed readout; its step keys
// are hidden, and Up and Down still step the value.
GtkWidget *settings_readout_new(GtkSpinButton *value,const char *unit);
// A slide switch. The cap covers the unused word; the chosen one shows lit.
GtkWidget *settings_switch_new(const char *name);
// A recess in the plate around child.
GtkWidget *settings_pocket_new(GtkWidget *child);

#endif
