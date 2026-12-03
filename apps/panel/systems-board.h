#ifndef MOTHERSHIP_SYSTEMS_BOARD_H
#define MOTHERSHIP_SYSTEMS_BOARD_H
#include <gtk/gtk.h>

// The Systems board: Sound, Bluetooth, Network (Wi-Fi) and Power control,
// projected above the Systems dock button on Home.
enum systems_module { SYSTEMS_LAST=-1, SYSTEMS_SOUND=0, SYSTEMS_BLUETOOTH=1, SYSTEMS_NETWORK=2, SYSTEMS_POWER=3 };

void systems_board_init(GtkOverlay *root,void (*region)(void));
// The shell's opener, which enforces Home scope and takes the keyboard;
// systems_board_open_network() goes through it.
void systems_board_set_opener(void (*opener)(enum systems_module));
GtkWidget *systems_board_widget(void);
// Open and owning input; false while the close animation runs.
gboolean systems_board_visible(void);
// The module shown, or last shown while closed.
enum systems_module systems_board_module(void);
void systems_board_open(enum systems_module module);
gboolean systems_board_close(void);
void systems_board_layout(int width,int height,int anchor_x,int bottom);
void systems_board_scan(void);
// Opens Network and requests one Wi-Fi scan.
void systems_board_wifi_scan(void);
// Opens Network with that network's row focused, and its password field
// when it needs one. key is a struct wifi_network key.
void systems_board_open_network(const char *key);
// The open board's rectangle in output logical px, for the Home map.
gboolean systems_board_bounds(double *x,double *y,double *w,double *h);
// The board's 20-unit device glyphs, shared with the Home map.
void systems_glyph_path(cairo_t *cr,const char *glyph);
void systems_ship_mark_path(cairo_t *cr,double cx,double cy,double scale);
const char *systems_bt_glyph(const char *icon);
gboolean systems_board_toggle_sound_mute(gboolean input);
gboolean systems_board_set_volume(gboolean input,int percent);
// GTK thread: battery, profile, backlight or Night watch changed.
void systems_board_power_changed(void);
// Thread-safe: sound state from the Panel's pactl watcher.
void systems_board_sound_post(const char *);
// GTK thread: the privacy lamp's note beside Input ("In use by …"), or
// why the capture watch cannot run; empty clears it.
void systems_board_capture(const char *);
#endif
