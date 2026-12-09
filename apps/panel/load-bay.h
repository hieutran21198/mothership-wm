#ifndef MOTHERSHIP_LOAD_BAY_H
#define MOTHERSHIP_LOAD_BAY_H
#include <gtk/gtk.h>

// The Load bay: live CPU and RAM by app or process in Home's right bay,
// built as a mirrored Comms case
// (docs/software-knowledges/flows/watch-machine-load.md).
// keys(TRUE) asks for the keyboard on a click; keys(FALSE) hands it back
// when Esc leaves a pinned bay.
// resized() asks the Panel to lay out again after the case changes size.
void load_bay_init(GtkOverlay *root,void (*closed)(void),void (*keys)(gboolean),void (*resized)(void),
	void (*region)(void));
GtkWidget *load_bay_widget(void);
gboolean load_bay_visible(void);
// take_keys moves focus into the list; a pinned bay opens without it.
gboolean load_bay_open(gboolean take_keys);
gboolean load_bay_close(void);
void load_bay_focus(void);
// Home Panel setting: keep the bay open whenever Home has room for it.
void load_bay_set_pinned(gboolean enabled);
gboolean load_bay_pinned(void);
// The bay's cap in output px, right-aligned at right; width 0 hides it.
// The case sizes to its content inside the cap.
void load_bay_layout(int right,int y,int max_width,int max_height);
// Rows under both thresholds are quiet and hidden until H; 0 turns one off.
void load_bay_set_thresholds(double cpu_percent,int ram_mib);
// The fleet's right bound while the bay is shown, else 0.
int load_bay_reserved_left(void);
// Thread-safe: whether the sampler should read processes this tick.
int load_bay_sampling(void);
// Thread-safe: rows from the Go sampler (see loadRowsText) and counts.
void load_bay_post(const char *rows,int apps,int processes,int mode,int sort);
// GTK thread: the readout's 60 s history and its summaries.
void load_bay_history(const double *cpu,const double *ram,const char *cpu_text,const char *ram_text);
#endif
