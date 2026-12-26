#include "../window-decoration.h"
#include "../window-status.h"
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

static void titles(void) {
	char out[64];
	assert(window_status_title("Brave","Weekly sync - Brave",out,sizeof(out)) && !strcmp(out,"Weekly sync"));
	// A title may end in the first words of a longer app name.
	assert(window_status_title("Brave Web Browser","A - B - Brave",out,sizeof(out)) && !strcmp(out,"A - B"));
	assert(window_status_title("Brave Web Browser","Plan - Bra",out,sizeof(out)) && !strcmp(out,"Plan - Bra"));
	assert(window_status_title("Brave Web Browser","Plan - ",out,sizeof(out)) && !strcmp(out,"Plan - "));
	assert(window_status_title("Notes","ideas.md",out,sizeof(out)) && !strcmp(out,"ideas.md"));
	assert(window_status_title("Zed","mothership \xe2\x80\x94 Zed",out,sizeof(out)) && !strcmp(out,"mothership"));
	// Without an app name the frame already shows the title.
	assert(!window_status_title(NULL,"Notes",out,sizeof(out)));
	assert(!window_status_title("","Notes",out,sizeof(out)));
	assert(!window_status_title("Notes","Notes",out,sizeof(out)));
	assert(!window_status_title("Notes",NULL,out,sizeof(out)));
	// An animated spinner never reaches the frame.
	assert(window_status_title("Ghostty","\xe2\xa0\x90 Claude Code",out,sizeof(out)) && !strcmp(out,"Claude Code"));
	assert(window_status_title("Ghostty","\xe2\x9c\xb3 Claude Code",out,sizeof(out)) && !strcmp(out,"Claude Code"));
	assert(window_status_title("Ghostty","~/src",out,sizeof(out)) && !strcmp(out,"~/src"));
	// A long title ends on a whole character.
	char small[5];
	assert(window_status_title("A","abc\xc3\xa9",small,sizeof(small)) && !strcmp(small,"abc"));
	window_status_hung(12400,out,sizeof(out));
	assert(!strcmp(out,"Not responding 12 s"));
	window_status_hung(125000,out,sizeof(out));
	assert(!strcmp(out,"Not responding 2 min"));
}

int main(void) {
	titles();
	kinds();
	fit();
	geometry();
	client_grabs();
	return 0;
}
