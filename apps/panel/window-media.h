#ifndef MOTHERSHIP_WINDOW_MEDIA_H
#define MOTHERSHIP_WINDOW_MEDIA_H

#include <glib.h>
#include <stdint.h>

// Media decks in window frames (window-frame.md#media-deck). The Panel owns
// the players; the WM draws each deck and reports its presses.
void window_media_sync(void);
void window_media_focus(uint64_t id, gboolean deck);
void window_media_action(uint64_t id, uint32_t action, uint32_t position_ms);
void window_media_art(guint generation, const guint8 *bytes, gsize length);
// Wheel steps over a deck change that window's audio volume by 5% each.
void window_media_volume(uint64_t id, int32_t steps);
// The volume after a step, from the audio worker; percent < 0 means no change.
void window_media_volume_result(uint64_t id, int percent, gboolean muted);
// Spectrum levels for one source; NULL clears its deck.
void window_media_levels(guint source, const double *levels);
// The source whose deck is on the keyboard-focused window, or 0.
guint window_media_focused_source(void);
gboolean window_media_shows(guint source);
void window_media_connected(void);
void window_media_disconnected(void);

#endif
