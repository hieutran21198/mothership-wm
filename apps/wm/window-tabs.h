#ifndef MOTHERSHIP_WINDOW_TABS_H
#define MOTHERSHIP_WINDOW_TABS_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

// Which windows of one Node share a frame as tabs. A stack is a nonzero
// number; only its open tab takes a place in the layout.
struct window_tab {
	const char *app;
	uint64_t stack,rank;
	// joins: may enter a frame by itself. hosts: its frame may receive others.
	bool joins,hosts;
	// placed: already side by side with other windows, so its place is kept.
	bool placed;
	bool open,wants;
};

static inline bool window_tab_same_app(const struct window_tab *a,const struct window_tab *b) {
	return a->app && b->app && *a->app && strcmp(a->app,b->app)==0;
}

// Give every joining window without a stack the most recently used frame of
// its app, starting a stack where that frame holds a single window.
static inline void window_tabs_join(struct window_tab *t,int n,uint64_t *next) {
	for(int i=0;i<n;i++) {
		if(t[i].stack || !t[i].joins) continue;
		int host=-1;
		for(int j=0;j<n;j++) {
			if(j==i || !t[j].hosts || !window_tab_same_app(&t[i],&t[j])) continue;
			if(host<0 || t[j].rank>t[host].rank) host=j;
		}
		if(host<0) continue;
		if(!t[host].stack) t[host].stack=++*next;
		t[i].stack=t[host].stack;
	}
}

// The tab to open in a stack, and the one whose frame it takes over, or -1.
static inline int window_tabs_open(const struct window_tab *t,int n,uint64_t stack,int *frame) {
	int from=-1,wants=-1,recent=-1;
	for(int i=0;i<n;i++) {
		if(t[i].stack!=stack) continue;
		if(t[i].wants) wants=i;
		if(recent<0 || t[i].rank>t[recent].rank) recent=i;
		if(from<0) {from=i;continue;}
		const struct window_tab *a=&t[i],*b=&t[from];
		// The open tab owns the frame. A new stack takes the frame of a placed
		// window, then of the one used last; a new window owns none yet.
		if(a->open!=b->open) {if(a->open) from=i;}
		else if(a->placed!=b->placed) {if(a->placed) from=i;}
		else if(a->wants!=b->wants) {if(b->wants) from=i;}
		else if(a->rank>b->rank) from=i;
	}
	*frame=from;
	if(wants>=0 || from<0) return wants;
	return t[from].open?from:recent;
}

// An app often redraws its title bar only after it has the keyboard, one frame
// after a stale one. The old picture stays until the new tab has settled, so
// a switch changes the frame once. An app that never redraws waits briefly.
enum { TAB_HOLD_IDLE=64, TAB_HOLD_NEXT=50, TAB_HOLD_MOST=160 };
static inline bool window_tab_settled(bool sized,int redraws,int64_t held,int64_t since_redraw) {
	if(held>=TAB_HOLD_MOST) return true;
	if(!sized) return false;
	return redraws>1 || (redraws>0?since_redraw>=TAB_HOLD_NEXT:held>=TAB_HOLD_IDLE && since_redraw>=TAB_HOLD_NEXT);
}

#endif
