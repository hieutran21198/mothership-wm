#ifndef MOTHERSHIP_MUSTER_BOARD_H
#define MOTHERSHIP_MUSTER_BOARD_H
#include <gtk/gtk.h>

// The Muster roll board on Home: the last fleet, offered at the first Home
// of a session. text is one header line "subtitle\tmode" (mode 0 Ask,
// 1 Always, 2 Off) and one line per Node: name, station · layout, app chips
// joined by ",", app count. Answers go to panelMusterAnswer(muster, chosen
// Node names joined by "\n"), panelMusterMode(mode) and panelMusterLater().
void muster_board_init(GtkOverlay *root, void (*changed)(void));
gboolean muster_board_open(const char *text);
// While mustering: a row's status ("Queued", "Launching 1/2", "Ready",
// "3 of 4 · 1 missing"); amber marks an incomplete Node.
void muster_board_status(const char *node, const char *status, gboolean amber);
// All Nodes settled: the board folds to one summary line and leaves.
void muster_board_done(const char *summary);
void muster_board_close(void);
gboolean muster_board_visible(void);
// TRUE while the board takes the keyboard (the offer, not the progress).
gboolean muster_board_wants_keys(void);
GtkWidget *muster_board_widget(void);
// The board's right edge while it is open, else 0: ships keep clear of it.
int muster_board_right(void);
void muster_board_layout(int x, int y, int max_width, int max_height);
#endif
