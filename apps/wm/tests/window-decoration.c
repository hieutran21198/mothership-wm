#include "../window-decoration.h"
#include <assert.h>

static void kinds(void) {
	// Layouts without a Mothership frame keep client decorations.
	assert(frame_kind_for(false,800,600,FRAME_CLIENT_SERVER)==FRAME_NONE);
	assert(frame_kind_for(false,800,600,FRAME_CLIENT_NONE)==FRAME_NONE);
	// The WM chooses server-side when the client accepts it.
	assert(frame_kind_for(true,800,600,FRAME_CLIENT_ANY)==FRAME_FULL);
	assert(frame_kind_for(true,800,600,FRAME_CLIENT_SERVER)==FRAME_FULL);
	// A client that keeps its header keeps client-side mode in the same frame.
	assert(frame_kind_for(true,800,600,FRAME_CLIENT_CLIENT)==FRAME_BEZEL);
	assert(frame_kind_for(true,800,600,FRAME_CLIENT_NONE)==FRAME_BEZEL);
}

static void fit(void) {
	int edge=WINDOW_CHROME_EDGE,bottom=WINDOW_CHROME_BOTTOM;
	assert(frame_kind_for(true,2*edge,600,FRAME_CLIENT_ANY)==FRAME_NONE);
	assert(frame_kind_for(true,2*edge+1,600,FRAME_CLIENT_ANY)==FRAME_FULL);
	assert(frame_kind_for(true,800,WINDOW_CHROME_EDGE+bottom,FRAME_CLIENT_ANY)==FRAME_NONE);
	assert(frame_kind_for(true,800,WINDOW_CHROME_EDGE+bottom+1,FRAME_CLIENT_ANY)==FRAME_FULL);
	// Both frames share one shape, so they need the same room.
	assert(frame_kind_for(true,800,edge+bottom+1,FRAME_CLIENT_NONE)==FRAME_BEZEL);
	assert(frame_kind_for(true,800,edge+bottom,FRAME_CLIENT_NONE)==FRAME_NONE);
}

static void geometry(void) {
	assert(frame_top(FRAME_FULL)==WINDOW_CHROME_EDGE);
	assert(frame_top(FRAME_BEZEL)==WINDOW_CHROME_EDGE);
	assert(frame_top(FRAME_NONE)==0);
	assert(frame_bottom(FRAME_BEZEL)==WINDOW_CHROME_BOTTOM);
	assert(frame_bottom(FRAME_NONE)==0);
	assert(frame_edge(FRAME_FULL)==WINDOW_CHROME_EDGE);
	assert(frame_edge(FRAME_NONE)==0);
	assert(frame_server_side(FRAME_FULL));
	assert(!frame_server_side(FRAME_BEZEL));
	assert(!frame_server_side(FRAME_NONE));
}

static void client_grabs(void) {
	// floating, maximized, grouped, resizable, resize
	assert(frame_honors_client_grab(true,false,false,false,false));
	assert(frame_honors_client_grab(true,false,false,true,true));
	assert(!frame_honors_client_grab(true,false,false,false,true));
	assert(!frame_honors_client_grab(false,false,false,true,false));
	assert(!frame_honors_client_grab(true,true,false,true,false));
	assert(!frame_honors_client_grab(true,false,true,true,false));
}

int main(void) {
	kinds();
	fit();
	geometry();
	client_grabs();
	return 0;
}
