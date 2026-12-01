//go:build linux && cgo && panel

#include "../../internal/shellpaint/paint.h"
#include "map-intro.h"
#include "shell-paint.h"
#include "shell-type.h"
#include <math.h>

static void solid(GtkSnapshot *snap,const GdkRGBA *color,double x,double y,double w,double h) {
	if (w<=0 || h<=0) return;
	graphene_rect_t box=GRAPHENE_RECT_INIT(x,y,w,h);
	gtk_snapshot_append_color(snap,color,&box);
}

static void diagonal(GtkSnapshot *snap,const GdkRGBA *color,double x,double y,double size,int rise,double weight) {
	if (size<=0) return;
	graphene_point_t origin=GRAPHENE_POINT_INIT(x,y);
	gtk_snapshot_save(snap);
	gtk_snapshot_translate(snap,&origin);
	gtk_snapshot_rotate(snap,45*rise);
	solid(snap,color,0,-weight*.5,size*G_SQRT2,weight);
	gtk_snapshot_restore(snap);
}

static void frame_primitives(GtkSnapshot *snap,const GdkRGBA *tint,double l,double t,
		double r,double b,double c,double weight) {
	// Eight thin primitives, not a stroke with full-map mask bounds.
	solid(snap,tint,l+c,t-weight*.5,r-l-2*c,weight);
	solid(snap,tint,l+c,b-weight*.5,r-l-2*c,weight);
	solid(snap,tint,l-weight*.5,t+c,weight,b-t-2*c);
	solid(snap,tint,r-weight*.5,t+c,weight,b-t-2*c);
	diagonal(snap,tint,l,t+c,c,-1,weight);
	diagonal(snap,tint,r-c,t,c,1,weight);
	diagonal(snap,tint,l,b-c,c,1,weight);
	diagonal(snap,tint,r-c,b,c,-1,weight);
}

static void frame_open(GtkSnapshot *snap,double x,double y,double w,double h,double progress,const GdkRGBA *border) {
	double t=CLAMP(progress,0,1);
	t=t*t*(3-2*t);
	double width=w*(.30+.70*t),height=h*t;
	const double weight=MAP_PERIMETER_WIDTH, edge=.5+MAP_PERIMETER_INSET;
	double l=x+(w-width)*.5+edge,r=l+width-2*edge;
	double top=y+(h-height)*.5+edge,bottom=top+height-2*edge;
	// Begin cyan, then resolve to the chosen border before the corner lock.
	const GdkRGBA tint={
		.45+(border->red-.45)*t,.83+(border->green-.83)*t,.91+(border->blue-.91)*t,
		MIN(1,border->alpha*(1.15-.15*t)),
	};
	if (height<2) {
		solid(snap,&tint,l,y+h*.5-weight*.5,r-l,weight);
		return;
	}
	double c=MIN(map_frame_cut_at(MAP_PERIMETER_INSET),(bottom-top)*.5);
	frame_primitives(snap,&tint,l,top,r,bottom,c,weight);
	const double g=MAP_INNER_OFFSET;
	if (bottom-top>2*g+2 && r-l>2*g) {
		const double inner_cut=MAX(0,c-g*(2-G_SQRT2));
		GdkRGBA inner=map_frame_inner_color(&tint);
		inner.alpha*=CLAMP((bottom-top-2*g-2)/16,0,1);
		frame_primitives(snap,&inner,l+g,top+g,r-g,bottom-g,inner_cut,MAP_INNER_WIDTH);
	}
}

// Engraved lettering on the plate: a light copy one pixel lower, then the ink.
static double engrave(cairo_t *cr,const char *text,double x,double mid,double size,double spacing,
		PangoWeight weight,double slant,double alpha) {
	PangoLayout *layout=pango_cairo_create_layout(cr);
	PangoFontDescription *font=shell_font_description(NULL,size,weight);
	pango_layout_set_font_description(layout,font);
	pango_font_description_free(font);
	PangoAttrList *attrs=pango_attr_list_new();
	pango_attr_list_insert(attrs,pango_attr_letter_spacing_new((int)(spacing*PANGO_SCALE)));
	pango_layout_set_attributes(layout,attrs);
	pango_attr_list_unref(attrs);
	pango_layout_set_text(layout,text,-1);
	int w,h;
	pango_layout_get_pixel_size(layout,&w,&h);
	cairo_save(cr);
	// Shear about the text's own middle so slanted capitals stay on the bar's axis.
	cairo_matrix_t shear;
	cairo_matrix_init(&shear,1,0,-slant,1,slant*mid,0);
	cairo_transform(cr,&shear);
	cairo_set_source_rgba(cr,1,1,1,.6*alpha);
	cairo_move_to(cr,x,mid-h*.5+1);
	pango_cairo_show_layout(cr,layout);
	shell_ink(cr,shell.metal_ink,alpha);
	cairo_move_to(cr,x,mid-h*.5);
	pango_cairo_show_layout(cr,layout);
	cairo_restore(cr);
	g_object_unref(layout);
	return w;
}

// The machined map frame: one plate around the opening. Its bar carries the
// scope label; the tray strip is seated in a pocket at its own corner.
static void machined_frame(cairo_t *cr,struct map_frame_box box,struct map_frame_box open,
		struct map_frame_bands bands,enum map_tray_corner tray) {
	struct shell_point outer[8],inner[8];
	shell_octagon(outer,box.x+.5,box.y+.5,box.width-1,box.height-1,MAP_FRAME_CUT);
	shell_octagon(inner,open.x,open.y,open.width,open.height,MAP_FRAME_CUT);
	shell_metal(cr,outer,8,inner,8,shell.metal,4,SHELL_SHADOW);
	shell_inner_shadow(cr,inner,8,10,.22);
	const struct map_frame_box seat=map_tray_box(box,tray);
	const gboolean left=seat.width>0 && map_tray_left(tray),low=seat.width>0 && map_tray_bottom(tray);
	if(seat.width>0) {
		// The strip's own contour, mirrored to its corner in clockwise order.
		const double w=seat.width,h=seat.height;
		struct shell_point pocket[5]={{0,0},{w-8,0},{w,8},{w,h},{h,h}};
		for(int i=0;i<5;i++) {
			if(left) pocket[i].x=w-pocket[i].x;
			if(low) pocket[i].y=h-pocket[i].y;
			pocket[i].x+=seat.x;pocket[i].y+=seat.y;
		}
		if(left!=low) for(int i=0;i<2;i++) {
			struct shell_point swap=pocket[i];pocket[i]=pocket[4-i];pocket[4-i]=swap;
		}
		cairo_save(cr);
		shell_contour(cr,outer,8,2);
		cairo_clip(cr);
		shell_bevel(cr,pocket,5,-2.4,0,shell.metal,TRUE,.78,.55);
		cairo_restore(cr);
	}
	// Fasteners at the bar ends, except under the tray.
	const double top=box.y+bands.top*.5,foot=box.y+box.height-bands.bottom*.5;
	for(int side=0;side<2;side++) for(int row=0;row<2;row++) {
		if(seat.width>0 && (side==0)==left && (row==1)==low) continue;
		const double band=row?bands.bottom:bands.top;
		shell_fastener(cr,side?box.x+box.width-24:box.x+24,row?foot:top,band>=32?4.8:3.6,TRUE);
	}
	if(box.width<520) return;
	double x=box.x+(shell.fasteners?52:28);
	if(seat.width>0 && left && !low) x=seat.x+seat.width+seat.height+18;
	x+=engrave(cr,"MOTHERSHIP",x,top,16,3.4,PANGO_WEIGHT_SEMIBOLD,.2,1)+12;
	x+=engrave(cr,"/",x,top,14,0,PANGO_WEIGHT_MEDIUM,0,.7)+14;
	engrave(cr,"HOME",x,top+.5,11,3,PANGO_WEIGHT_SEMIBOLD,0,1);
}

static void steady_frame_piece(GtkSnapshot *s,graphene_rect_t frame,graphene_rect_t bounds,
		const GdkRGBA *border,enum map_tray_corner tray) {
	if (bounds.size.width<=0 || bounds.size.height<=0) return;
	cairo_t *cr=gtk_snapshot_append_cairo(s,&bounds);
	const struct map_frame_box box={frame.origin.x,frame.origin.y,frame.size.width,frame.size.height};
	const struct map_frame_bands bands=map_frame_bands(shell.machined,tray);
	const struct map_frame_box open=map_frame_opening(box,bands);
	if(open.width<box.width) machined_frame(cr,box,open,bands,tray);
	else map_frame_strokes_tray(cr,frame.origin.x,frame.origin.y,frame.size.width,frame.size.height,border,tray);
	cairo_destroy(cr);
}
void map_frame_snapshot(GtkSnapshot *snap,graphene_rect_t frame,const GdkRGBA *border,enum map_tray_corner tray) {
	double l=frame.origin.x,r=l+frame.size.width;
	double t=frame.origin.y,b=t+frame.size.height;
	// Disjoint integer-aligned boxes; no full-view Cairo raster target.
	double xl=l+16,xr=r-16,yt=t+16,yb=b-16;
	const struct map_frame_box box={l,t,frame.size.width,frame.size.height};
	const struct map_frame_bands bands=map_frame_bands(shell.machined,tray);
	if(map_frame_opening(box,bands).width<box.width) {
		// Four disjoint pieces around the opening. Each reaches past the plate for
		// its contact shadow and into the opening for the wall's shadow.
		const double out=8,in=10,top=bands.top+in,foot=bands.bottom+in,side=bands.side+in;
		steady_frame_piece(snap,frame,GRAPHENE_RECT_INIT(l-out,t-out,frame.size.width+2*out,top+out),border,tray);
		steady_frame_piece(snap,frame,GRAPHENE_RECT_INIT(l-out,b-foot,frame.size.width+2*out,foot+out),border,tray);
		steady_frame_piece(snap,frame,GRAPHENE_RECT_INIT(l-out,t+top,side+out,b-t-top-foot),border,tray);
		steady_frame_piece(snap,frame,GRAPHENE_RECT_INIT(r-side,t+top,side+out,b-t-top-foot),border,tray);
		return;
	}
	if(tray==MAP_TRAY_HIDDEN) {
		steady_frame_piece(snap,frame,GRAPHENE_RECT_INIT(xl,t-2,xr-xl,9),border,tray);
		steady_frame_piece(snap,frame,GRAPHENE_RECT_INIT(xl,b-7,xr-xl,9),border,tray);
		steady_frame_piece(snap,frame,GRAPHENE_RECT_INIT(l-2,yt,9,yb-yt),border,tray);
		steady_frame_piece(snap,frame,GRAPHENE_RECT_INIT(r-7,yt,9,yb-yt),border,tray);
		steady_frame_piece(snap,frame,GRAPHENE_RECT_INIT(l-2,t-2,18,18),border,tray);
		steady_frame_piece(snap,frame,GRAPHENE_RECT_INIT(xr,t-2,18,18),border,tray);
		steady_frame_piece(snap,frame,GRAPHENE_RECT_INIT(l-2,yb,18,18),border,tray);
		steady_frame_piece(snap,frame,GRAPHENE_RECT_INIT(xr,yb,18,18),border,tray);
		return;
	}
	if(map_tray_bottom(tray)) yb-=MAP_TRAY_DEPTH;
	else yt+=MAP_TRAY_DEPTH;
	steady_frame_piece(snap,frame,GRAPHENE_RECT_INIT(l-2,t-2,r-l+4,yt-t+2),border,tray);
	steady_frame_piece(snap,frame,GRAPHENE_RECT_INIT(l-2,yb,r-l+4,b-yb+2),border,tray);
	steady_frame_piece(snap,frame,GRAPHENE_RECT_INIT(l-2,yt,9,yb-yt),border,tray);
	steady_frame_piece(snap,frame,GRAPHENE_RECT_INIT(r-7,yt,9,yb-yt),border,tray);
}

static void lock_corners(GtkSnapshot *snap,double l,double t,double r,double b,GdkRGBA tint) {
	const double c=map_frame_cut_at(MAP_PERIMETER_INSET), leg=8, weight=MAP_PERIMETER_WIDTH;
	for(int i=0;i<4;i++) {
		double x=i%2?r:l,y=i/2?b:t;
		solid(snap,&tint,i%2?x-c-leg:x+c,y-weight*.5,leg,weight);
		solid(snap,&tint,x-weight*.5,i/2?y-c-leg:y+c,weight,leg);
		diagonal(snap,&tint,i%2?x-c:x,i%2?y:y+(i/2?-c:c),c,(i%2) != (i/2)?1:-1,weight);
	}
}

const struct map_radar_stop map_radar_stops[MAP_RADAR_STOPS]={
	{0,{.24,.68,.82,0}},{.82,{.24,.68,.82,.067}},
	{.98,{.47,.86,.95,.23}},{1,{.47,.86,.95,0}},
};

struct map_radar_sample map_radar_sample_at(graphene_rect_t frame,gint64 elapsed,gint64 duration) {
	double x=frame.origin.x,y=frame.origin.y,w=frame.size.width,h=frame.size.height;
	double width=MIN(112,w*.16),head=x+(w+width)*CLAMP(elapsed/(double)duration,0,1);
	return (struct map_radar_sample){x+.5,y+.5,x+w-.5,y+h-.5,MAP_FRAME_CUT,head-width,head+MAP_RADAR_TIP,width+MAP_RADAR_TIP};
}

GdkRGBA map_radar_lock_color(gint64 elapsed,const GdkRGBA *border) {
	return shell_rgba(shell.focus,.32*MIN(1,border->alpha/.62)*MAX(0,1-elapsed/100000.));
}

static void band(GtkSnapshot *snap,double x,double y,double r,double b,double tail,double head) {
	x=MAX(x,tail);r=MIN(r,head);
	if (r<=x || b<=y) return;
	graphene_rect_t beam=GRAPHENE_RECT_INIT(x,y,r-x,b-y);
	graphene_point_t from=GRAPHENE_POINT_INIT(tail,y),to=GRAPHENE_POINT_INIT(head,y);
	GskColorStop stops[MAP_RADAR_STOPS];
	for (int i=0;i<MAP_RADAR_STOPS;i++)
		stops[i]=(GskColorStop){map_radar_stops[i].at,map_radar_stops[i].color};
	gtk_snapshot_append_linear_gradient(snap,&beam,&from,&to,stops,G_N_ELEMENTS(stops));
}

static void corner(GtkSnapshot *snap,double x,double y,int i,double c,double tail,double head) {
	if (head<=x || tail>=x+c) return;
	GskPathBuilder *builder=gsk_path_builder_new();
	gsk_path_builder_move_to(builder,x+(i%2?0:c),y+(i/2?0:c));
	gsk_path_builder_line_to(builder,x+(i%2?c:0),y+(i/2?0:c));
	gsk_path_builder_line_to(builder,x+(i%2?0:c),y+(i/2?c:0));
	gsk_path_builder_close(builder);
	GskPath *path=gsk_path_builder_free_to_path(builder);
	gtk_snapshot_push_fill(snap,path,GSK_FILL_RULE_WINDING);
	band(snap,x,y,x+c,y+c,tail,head);
	gtk_snapshot_pop(snap);
	gsk_path_unref(path);
}

void map_intro_snapshot(GtkSnapshot *snap,graphene_rect_t frame,gint64 elapsed,gint64 scan_us,const GdkRGBA *border,const graphene_rect_t *exclude) {
	double x=frame.origin.x,y=frame.origin.y,w=frame.size.width,h=frame.size.height;
	if (elapsed<MAP_INTRO_FRAME_US) {
		frame_open(snap,x,y,w,h,(double)elapsed/MAP_INTRO_FRAME_US,border);
		return;
	}
	gint64 passed=elapsed-MAP_INTRO_FRAME_US;
	if (passed>=scan_us) return;
	struct map_radar_sample s=map_radar_sample_at(frame,passed,scan_us);
	double l=s.left,r=s.right,top=s.top,b=s.bottom,c=s.cut;
	GtkSnapshot *beam=gtk_snapshot_new();
	band(beam,l,top+c,r,b-c,s.tail,s.head);
	band(beam,l+c,top,r-c,top+c,s.tail,s.head);
	band(beam,l+c,b-c,r-c,b,s.tail,s.head);
	for(int i=0;i<4;i++)
		corner(beam,i%2?r-c:l,i/2?b-c:top,i,c,s.tail,s.head);
	GskRenderNode *node=gtk_snapshot_free_to_node(beam);
	if(node) {
		graphene_rect_t bounds,pieces[4];
		gsk_render_node_get_bounds(node,&bounds);
		int count=map_radar_visible_rects(bounds,exclude,pieces);
		for(int i=0;i<count;i++) {
			gtk_snapshot_push_clip(snap,&pieces[i]);
			gtk_snapshot_append_node(snap,node);
			gtk_snapshot_pop(snap);
		}
		gsk_render_node_unref(node);
	}
	GdkRGBA lock=map_radar_lock_color(passed,border);
	if (lock.alpha>0) {
		double shift=-MAP_PERIMETER_INSET;
		lock_corners(snap,l-shift,top-shift,r+shift,b+shift,lock);
	}
}
