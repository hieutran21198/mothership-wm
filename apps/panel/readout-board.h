#ifndef MOTHERSHIP_READOUT_BOARD_H
#define MOTHERSHIP_READOUT_BOARD_H
#include <gtk/gtk.h>

// Home readout boards: Load (CPU and RAM history) and a read-only month
// calendar. Each unfolds above its readout, 16 px above the dock.
enum readout_board_kind { READOUT_BOARD_NONE, READOUT_BOARD_LOAD, READOUT_BOARD_CALENDAR };

void readout_board_init(GtkOverlay *root,void (*region)(void));
GtkWidget *readout_board_widget(void);
// The open board that owns input; NONE while closed or folding away.
enum readout_board_kind readout_board_shown(void);
void readout_board_open(enum readout_board_kind kind);
gboolean readout_board_close(void);
// Anchors are the openers' centers in output px; the board centers on its own.
void readout_board_layout(int width,int bottom,int load_anchor,int calendar_anchor);
// Thread-safe: 60 one-second CPU and RAM percents oldest first (-1 is a gap),
// their summaries and the long date for the clock.
void readout_board_post(const double *cpu,const double *ram,int n,
	const char *cpu_text,const char *ram_text,const char *day);
#endif
