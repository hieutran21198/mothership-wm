#include <assert.h>
#include <stdio.h>
#include "../window-tabs.h"

int main(void) {
	uint64_t next=0;
	int frame;
	// A new window joins the most recently used frame of its app only.
	struct window_tab t[]={
		{.app="brave",.rank=4,.joins=true,.hosts=true},
		{.app="ghostty",.rank=9,.joins=true,.hosts=true},
		{.app="brave",.rank=0,.joins=true,.hosts=true,.wants=true},
		{.app="",.rank=1,.joins=true,.hosts=true},
		{.app="",.rank=2,.joins=true,.hosts=true},
		{.app=NULL,.rank=2,.joins=true,.hosts=true},
	};
	window_tabs_join(t,6,&next);
	assert(t[0].stack==1 && t[2].stack==1 && next==1);
	assert(!t[1].stack && !t[3].stack && !t[4].stack && !t[5].stack);
	assert(window_tabs_open(t,6,1,&frame)==2 && frame==0);
	// Once settled the open tab stays open, whatever its rank.
	t[2].wants=false;t[2].open=true;
	assert(window_tabs_open(t,6,1,&frame)==2 && frame==2);

	// Turning the setting on gathers three windows in the last used frame.
	struct window_tab all[]={
		{.app="a",.rank=3,.joins=true,.hosts=true},
		{.app="a",.rank=7,.joins=true,.hosts=true},
		{.app="a",.rank=5,.joins=true,.hosts=true},
	};
	window_tabs_join(all,3,&next);
	assert(all[0].stack==2 && all[1].stack==2 && all[2].stack==2);
	assert(window_tabs_open(all,3,2,&frame)==1 && frame==1);

	// A separated window neither joins nor hosts. Two side by side stay so,
	// and a third window becomes a tab of the one used last.
	struct window_tab apart[]={{.app="a",.rank=2},{.app="a",.rank=1,.joins=true,.hosts=true}};
	window_tabs_join(apart,2,&next);
	assert(!apart[0].stack && !apart[1].stack);
	struct window_tab side[]={
		{.app="a",.rank=2,.hosts=true,.placed=true},{.app="a",.rank=6,.hosts=true,.placed=true},
		{.app="a",.rank=8,.joins=true,.hosts=true},
	};
	window_tabs_join(side,3,&next);
	assert(!side[0].stack && side[1].stack==3 && side[2].stack==3);
	assert(window_tabs_open(side,3,3,&frame)==2 && frame==1);

	// The old picture gives way after the second redraw, never the stale first.
	assert(!window_tab_settled(true,0,0,0) && !window_tab_settled(true,1,20,15));
	assert(window_tab_settled(true,2,20,0) && window_tab_settled(true,1,70,TAB_HOLD_NEXT));
	assert(window_tab_settled(true,0,TAB_HOLD_IDLE,TAB_HOLD_IDLE));
	assert(!window_tab_settled(false,3,90,0) && window_tab_settled(false,0,TAB_HOLD_MOST,0));
	puts("Verified same-app window tabs: joining, the open tab, separated and side-by-side windows.");
	return 0;
}
