//go:build linux && cgo && panel

#include "map-tag.h"
#include "shell-paint.h"
#include "shell-type.h"
#include <math.h>

GdkRGBA map_tag_steel,map_tag_bright,map_tag_read,map_tag_amber,map_tag_green,map_tag_purple;

// On the chart the unread compartment is a tinted metal label.
static unsigned read_face(void) {
	return shell.machined?shell_mix(shell.focus,shell.metal,.35):shell.focus;
}

// Resolve the tag colors after each palette change.
void map_tag_palette(void) {
	map_tag_steel=shell_rgba(shell.focus,.35);
	map_tag_bright=shell_rgba(shell_mix(shell.focus,shell.text,.55),.85);
	map_tag_read=shell_rgba(read_face(),.95);
	map_tag_amber=shell_rgba(shell.accent,.9);
	map_tag_green=shell_rgba(shell.ok,.45);
	map_tag_purple=shell_rgba(shell.link,.5);
}

static double ease3(double t) { t=CLAMP(t,0,1); return 1-pow(1-t,3); }
static void rgba(cairo_t *cr,GdkRGBA c,double alpha) { cairo_set_source_rgba(cr,c.red,c.green,c.blue,c.alpha*alpha); }

void map_tag_style_init(struct map_tag_style *s,double height) {
	*s=(struct map_tag_style){.height=height,.edge=map_tag_steel,
		.ink=shell_rgba(shell.machined?shell.metal_ink:shell.text,1),.reveal=1,.trace=-1,.sweep=-1};
}

void map_tag_path(cairo_t *cr,double x,double y,double w,double h,double cut) {
	cairo_new_path(cr);
	cairo_move_to(cr,x+cut,y);
	cairo_line_to(cr,x+w,y);
	cairo_line_to(cr,x+w,y+h-cut);
	cairo_line_to(cr,x+w-cut,y+h);
	cairo_line_to(cr,x,y+h);
	cairo_line_to(cr,x,y+cut);
	cairo_close_path(cr);
}

static double text_width(PangoLayout *text) {
	PangoRectangle ink,logical;
	pango_layout_get_pixel_extents(text,&ink,&logical);
	return MAX(logical.width,ink.x+ink.width);
}

double map_tag_width(PangoLayout *text,double lead,const struct map_tag_seg *segs,int n) {
	double w=2*MAP_TAG_PAD+lead+(text?text_width(text):0);
	for(int i=0;i<n;i++) w+=MAX(0,segs[i].width);
	return w;
}

graphene_rect_t map_tag_draw(cairo_t *cr,double x,double cy,PangoLayout *text,
		const struct map_tag_seg *segs,int n,const struct map_tag_style *s) {
	const double h=s->height,cut=MAP_TAG_CUT,y=round(cy-h*.5)+.5;
	x=round(x)+.5;
	const double head=2*MAP_TAG_PAD+s->lead+(text?text_width(text):0);
	const double w=map_tag_width(text,s->lead,segs,n);
	graphene_rect_t box=GRAPHENE_RECT_INIT(x-.5,y-.5,w+1,h+1);
	if(s->reveal<=0) return GRAPHENE_RECT_INIT(x,y,0,h);
	cairo_save(cr);
	if(s->reveal<1) {
		cairo_rectangle(cr,x-2,y-3,(w+4)*ease3(s->reveal),h+6);
		cairo_clip(cr);
	}
	if(!s->printed) {
		map_tag_path(cr,x,y,w,h,cut);
		double g=CLAMP(s->glow,0,1);
		if(shell.machined) shell_ink(cr,shell_mix(shell.metal,SHELL_WHITE,.18*g),.97);
		else shell_ink(cr,shell_mix(shell.well,shell.glass,.25+.75*g),.8);
		cairo_fill(cr);
	}
	double sx=x+head;
	for(int i=0;i<n;i++) {
		const struct map_tag_seg *seg=&segs[i];
		if(seg->width<=.5) continue;
		cairo_save(cr);
		map_tag_path(cr,x,y,w,h,cut);
		cairo_clip(cr);
		cairo_rectangle(cr,sx,y,seg->width,h);
		cairo_clip(cr);
		rgba(cr,seg->fill,1);
		cairo_paint(cr);
		if(seg->draw) seg->draw(cr,seg,sx,y,seg->width,h);
		cairo_restore(cr);
		cairo_move_to(cr,sx,y+1);
		cairo_line_to(cr,sx,y+h-1);
		rgba(cr,seg->seam,1);
		cairo_set_line_width(cr,1);
		cairo_stroke(cr);
		sx+=seg->width;
	}
	if(s->sweep>=0 && s->sweep<1) {
		cairo_save(cr);
		map_tag_path(cr,x,y,w,h,cut);
		cairo_clip(cr);
		double px=x-40+(w+80)*s->sweep;
		cairo_pattern_t *p=cairo_pattern_create_linear(px-40,0,px+40,0);
		shell_stop(p,0,shell.accent,0);
		shell_stop(p,.5,shell.accent,.45);
		shell_stop(p,1,shell.accent,0);
		cairo_set_source(cr,p);
		cairo_paint(cr);
		cairo_pattern_destroy(p);
		cairo_restore(cr);
	}
	if(!s->printed) {
		map_tag_path(cr,x,y,w,h,cut);
		rgba(cr,s->edge,1);
		cairo_set_line_width(cr,1);
		cairo_stroke(cr);
	}
	if(s->trace>=0 && s->trace<1) {
		double per=2*(w+h);
		double dash[]={per*.16,per};
		cairo_set_dash(cr,dash,2,-s->trace*per);
		map_tag_path(cr,x,y,w,h,cut);
		shell_ink(cr,s->printed?shell.focus_metal:shell_mix(shell.focus,SHELL_WHITE,.45),1);
		cairo_set_line_width(cr,1.6);
		cairo_stroke(cr);
		cairo_set_dash(cr,NULL,0,0);
	}
	if(s->bar) {
		cairo_rectangle(cr,x,y+cut,2.5,h-cut-.5);
		shell_ink(cr,s->printed?shell.focus_metal:shell_mix(shell.focus,SHELL_WHITE,.75),1);
		cairo_fill(cr);
	}
	if(text) {
		PangoRectangle ink,logical;
		pango_layout_get_pixel_extents(text,&ink,&logical);
		cairo_move_to(cr,x+MAP_TAG_PAD+s->lead,round(y+h*.5-(logical.y+logical.height*.5)));
		if(s->printed) {
			// A fine paper keyline keeps ink legible over high-contrast custom terrain.
			pango_cairo_layout_path(cr,text);
			shell_ink(cr,shell.metal,.85);
			cairo_set_line_width(cr,1.5);
			cairo_stroke_preserve(cr);
			rgba(cr,s->ink,1);
			cairo_fill(cr);
			cairo_restore(cr);
			return box;
		}
		rgba(cr,s->ink,1);
		pango_cairo_show_layout(cr,text);
	}
	cairo_restore(cr);
	return box;
}

static PangoLayout *small_layout(cairo_t *cr,const char *text,double size) {
	PangoLayout *layout=pango_cairo_create_layout(cr);
	PangoFontDescription *font=shell_font_description(NULL,size,PANGO_WEIGHT_SEMIBOLD);
	pango_layout_set_font_description(layout,font);
	pango_font_description_free(font);
	pango_layout_set_text(layout,text,-1);
	return layout;
}

static void centred_text(cairo_t *cr,const char *text,double cx,double cy,GdkRGBA ink,double alpha,double size) {
	if(!text || !*text || alpha<=0) return;
	PangoLayout *layout=small_layout(cr,text,size);
	int w,h;
	pango_layout_get_pixel_size(layout,&w,&h);
	cairo_move_to(cr,round(cx-w*.5),round(cy-h*.5));
	rgba(cr,ink,alpha);
	pango_cairo_show_layout(cr,layout);
	g_object_unref(layout);
}

static void draw_count(cairo_t *cr,const struct map_tag_seg *seg,double x,double y,double w,double h) {
	double cx=x+w*.5-1,cy=y+h*.5;
	if(seg->previous && seg->roll<1) {
		double p=ease3(seg->roll);
		centred_text(cr,seg->previous,cx,cy-p*12,seg->ink,1-p,12);
		centred_text(cr,seg->text,cx,cy+(1-p)*12,seg->ink,p,12);
	} else centred_text(cr,seg->text,cx,cy,seg->ink,1,12);
}

void map_tag_seg_count(struct map_tag_seg *seg,const char *text,const char *previous,double roll,double flash) {
	flash=CLAMP(flash,0,1);
	const unsigned base=read_face();
	*seg=(struct map_tag_seg){.width=MAP_TAG_COUNT_WIDTH,
		.fill=shell_rgba(shell_mix(base,SHELL_WHITE,.3*flash),shell.machined?1:.95),
		.seam=shell_rgba(shell.machined?shell.focus_metal:shell_mix(base,SHELL_WHITE,.5),.9),
		.draw=draw_count,.text=text,.previous=previous,.roll=roll,
		.ink=shell_rgba(shell.machined?shell.metal_ink:shell_mix(shell.well,SHELL_BLACK,.3),1)};
}

static void draw_mark(cairo_t *cr,const struct map_tag_seg *seg,double x,double y,double w,double h) {
	centred_text(cr,"!",x+w*.5,y+h*.5,seg->ink,1,13);
}

void map_tag_seg_attention(struct map_tag_seg *seg,double open) {
	*seg=(struct map_tag_seg){.width=MAP_TAG_MARK_WIDTH*ease3(open),
		.fill=shell_rgba(shell_mix(shell.accent,SHELL_BLACK,.7),.92),.seam=shell_rgba(shell.accent,.8),.draw=draw_mark,.ink=shell_rgba(shell.accent,1)};
}

static void draw_bars(cairo_t *cr,const struct map_tag_seg *seg,double x,double y,double w,double h) {
	const double size=13,step=ease3(seg->step);
	double left=x+(w-15)*.5-1,base=y+h*.5+6;
	for(int i=0;i<4;i++) {
		double bh=(i+1)*size*.25,was=i<seg->bars_from,now=i<seg->bars,v=was+(now-was)*step;
		cairo_rectangle(cr,left+i*3.9,base-bh,2.6,bh);
		shell_ink(cr,shell.ok,.25);
		cairo_fill(cr);
		if(v>0) {
			cairo_rectangle(cr,left+i*3.9,base-bh*v,2.6,bh*v);
			shell_ink(cr,shell.ok,.95);
			cairo_fill(cr);
		}
	}
}

void map_tag_seg_bars(struct map_tag_seg *seg,int bars,int bars_from,double step) {
	*seg=(struct map_tag_seg){.width=MAP_TAG_BARS_WIDTH,.fill=shell_rgba(shell_mix(shell.ok,shell.well,.8),.88),.seam=shell_rgba(shell.ok,.6),
		.draw=draw_bars,.bars=CLAMP(bars,0,4),.bars_from=CLAMP(bars_from,0,4),.step=step};
}

static void draw_text(cairo_t *cr,const struct map_tag_seg *seg,double x,double y,double w,double h) {
	centred_text(cr,seg->text,x+w*.5,y+h*.5,seg->ink,1,12);
}

void map_tag_seg_text(struct map_tag_seg *seg,const char *text,double width,GdkRGBA fill,GdkRGBA seam,GdkRGBA ink) {
	*seg=(struct map_tag_seg){.width=width,.fill=fill,.seam=seam,.draw=draw_text,.text=text,.ink=ink};
}

static void draw_reactor(cairo_t *cr,const struct map_tag_seg *seg,double x,double y,double w,double h) {
	(void)w;
	const double bx=x+7,by=y+h*.5-5,fill=10*CLAMP(seg->level,.1,1);
	rgba(cr,seg->ink,.25);
	cairo_rectangle(cr,bx,by,3,10);
	cairo_fill(cr);
	rgba(cr,seg->ink,.95);
	cairo_rectangle(cr,bx,by+10-fill,3,fill);
	cairo_fill(cr);
	PangoLayout *layout=small_layout(cr,seg->text,11);
	int tw,th;
	pango_layout_get_pixel_size(layout,&tw,&th);
	cairo_move_to(cr,bx+7,round(y+h*.5-th*.5));
	rgba(cr,seg->ink,1);
	pango_cairo_show_layout(cr,layout);
	g_object_unref(layout);
}

void map_tag_seg_reactor(struct map_tag_seg *seg,const char *text,double level,gboolean hot,double open,double flash) {
	flash=CLAMP(flash,0,1);
	const unsigned hue=hot?shell.accent:shell.focus;
	const unsigned face=hot?shell_mix(shell.accent,SHELL_BLACK,.7):
		shell.machined?shell_mix(shell.metal,shell.focus,.18):shell_mix(shell.focus,shell.well,.82);
	*seg=(struct map_tag_seg){.width=MAP_TAG_REACTOR_WIDTH*ease3(open),
		.fill=shell_rgba(shell_mix(face,SHELL_WHITE,.3*flash),.92),
		.seam=shell_rgba(hot || !shell.machined?hue:shell.focus_metal,hot?.8:.55),
		.draw=draw_reactor,.text=text,.level=level,
		.ink=shell_rgba(hot || !shell.machined?hue:shell.metal_ink,1)};
}

PangoLayout *map_tag_name_layout(cairo_t *cr,const char *text,double max_width) {
	static PangoContext *measure;
	PangoLayout *layout;
	if(cr) layout=pango_cairo_create_layout(cr);
	else {
		if(!measure) measure=pango_font_map_create_context(pango_cairo_font_map_get_default());
		layout=pango_layout_new(measure);
	}
	PangoFontDescription *font=shell_font_description(NULL,12,PANGO_WEIGHT_SEMIBOLD);
	pango_layout_set_font_description(layout,font);
	pango_font_description_free(font);
	pango_layout_set_single_paragraph_mode(layout,TRUE);
	pango_layout_set_text(layout,text?text:"",-1);
	if(max_width>0 && text_width(layout)>max_width) {
		pango_layout_set_width(layout,(int)(max_width*PANGO_SCALE));
		pango_layout_set_ellipsize(layout,PANGO_ELLIPSIZE_END);
	}
	return layout;
}
