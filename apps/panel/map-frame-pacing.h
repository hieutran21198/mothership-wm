#pragma once

#include <glib.h>

struct map_frame_pacer {
	gint64 time, credit;
	int limit;
	gboolean draw;
};

// Share a decision across all callbacks on one frame clock. Carry fractional
// periods across refreshes, without emitting catch-up frames after a pause.
static inline gboolean map_frame_due(struct map_frame_pacer *p,gint64 now,int limit) {
	if(!limit) return TRUE;
	gint64 elapsed=now-p->time;
	if(p->limit!=limit || elapsed<0 || elapsed>250000) {
		*p=(struct map_frame_pacer){.time=now,.limit=limit,.draw=TRUE};
	} else if(elapsed) {
		p->time=now;
		p->credit+=elapsed*limit;
		p->draw=p->credit>=G_USEC_PER_SEC;
		p->credit%=G_USEC_PER_SEC;
	}
	return p->draw;
}
