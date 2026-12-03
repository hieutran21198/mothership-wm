#ifndef MOTHERSHIP_TRANSMIT_PICKER_H
#define MOTHERSHIP_TRANSMIT_PICKER_H
#include <gtk/gtk.h>

// The Transmit picker: an analog board over the current view that answers
// the ScreenCast backend. Rows arrive as lines of tab-separated fields:
// kind (d or w), group, title, detail, app. The answer goes back through
// panelTransmitAnswer(serial, index or -1, hold toasts).
void transmit_picker_init(GtkOverlay *root, void (*changed)(void));
gboolean transmit_picker_open(unsigned serial, const char *rows);
// Closes the picker of serial without an answer (the request timed out).
void transmit_picker_cancel(unsigned serial);
gboolean transmit_picker_visible(void);
GtkWidget *transmit_picker_widget(void);
void transmit_picker_layout(int width, int height);

// Live capture sessions from the WM, for the Sound board's Stop row.
void transmit_session_update(unsigned session, guint64 window, const char *connector, gboolean live);
int transmit_session_count(void);
// "1 display" / "2 windows" / "1 display · 1 window"; empty when none.
const char *transmit_session_summary(void);
#endif
