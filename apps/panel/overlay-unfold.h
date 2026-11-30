#ifndef MOTHERSHIP_OVERLAY_UNFOLD_H
#define MOTHERSHIP_OVERLAY_UNFOLD_H
#include <gtk/gtk.h>
#include <math.h>

struct overlay_unfold {
	double progress, from, target;
	gint64 start;
};

static inline void overlay_unfold_start(struct overlay_unfold *motion, gboolean open) {
	motion->from=motion->progress;
	motion->target=open?1.:0.;
	motion->start=0;
}

static inline void overlay_unfold_advance(struct overlay_unfold *motion, gint64 now, gboolean enabled) {
	if(!motion->start) motion->start=now;
	double duration=fabs(motion->target-motion->from)*(motion->target>motion->from?120000.:140000.);
	double t=enabled && duration>0. ? (now-motion->start)/duration : 1.;
	motion->progress=t>=1. ? motion->target : motion->from+(motion->target-motion->from)*t;
}

static inline void overlay_unfold_clip_bounds(GtkSnapshot *snapshot, const graphene_rect_t *bounds,
		double anchor, double progress) {
	double width=bounds->size.width;
	double span=progress*(2.-progress);
	double left=bounds->origin.x+CLAMP(anchor,0.,width)*(1.-span);
	gtk_snapshot_push_clip(snapshot,&GRAPHENE_RECT_INIT(left,bounds->origin.y,width*span,bounds->size.height));
}

static inline void overlay_unfold_clip(GtkSnapshot *snapshot, GtkWidget *widget, double anchor, double progress) {
	graphene_rect_t bounds=GRAPHENE_RECT_INIT(0,0,gtk_widget_get_width(widget),gtk_widget_get_height(widget));
	overlay_unfold_clip_bounds(snapshot,&bounds,anchor,progress);
}

#endif
