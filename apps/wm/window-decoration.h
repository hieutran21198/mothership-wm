#ifndef MOTHERSHIP_WINDOW_DECORATION_H
#define MOTHERSHIP_WINDOW_DECORATION_H

#include <stdbool.h>
#include "window-chrome.h"

// What the client negotiated through xdg-decoration.
enum frame_client {
	FRAME_CLIENT_NONE,   // no decoration object: the client draws its own header
	FRAME_CLIENT_ANY,    // object without a requested mode: the WM chooses
	FRAME_CLIENT_SERVER, // requested server-side
	FRAME_CLIENT_CLIENT, // requested client-side
};

enum frame_kind { FRAME_NONE, FRAME_FULL, FRAME_BEZEL };

// Logical metal around the client. Both frames share one shape; only the full
// frame carries the window actions.
static inline int frame_top(enum frame_kind kind) {
	return kind==FRAME_NONE?0:WINDOW_CHROME_EDGE;
}

static inline int frame_bottom(enum frame_kind kind) {
	return kind==FRAME_NONE?0:WINDOW_CHROME_BOTTOM;
}

static inline int frame_edge(enum frame_kind kind) {
	return kind==FRAME_NONE?0:WINDOW_CHROME_EDGE;
}

// Only Flow and Stage draw a Mothership frame. A client that keeps its
// own header gets a frame without actions, so a window never shows two
// sets. A slot too small for its metal draws no frame.
static inline enum frame_kind frame_kind_for(bool frame_layout,int width,int height,
		enum frame_client client) {
	if(!frame_layout) return FRAME_NONE;
	enum frame_kind kind=client==FRAME_CLIENT_ANY || client==FRAME_CLIENT_SERVER?
		FRAME_FULL:FRAME_BEZEL;
	if(width<=2*frame_edge(kind) || height<=frame_top(kind)+frame_bottom(kind)) return FRAME_NONE;
	return kind;
}

// Server-side mode lets the client drop its header; only the full frame
// replaces it with Mothership controls.
static inline bool frame_server_side(enum frame_kind kind) {
	return kind==FRAME_FULL;
}

// A move or resize request from a client header follows the gesture the
// WM already offers for that window. Layout owns every other placement.
static inline bool frame_honors_client_grab(bool floating,bool maximized,bool grouped,
		bool resizable,bool resize) {
	return floating && !maximized && !grouped && (!resize || resizable);
}

#endif
