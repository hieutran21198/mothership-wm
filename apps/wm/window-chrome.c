//go:build linux && cgo && wlroots

#include "../../internal/shellpaint/paint.h"
#include "window-chrome.h"
#include <cairo.h>
#include <drm_fourcc.h>
#include <math.h>
#include <pango/pangocairo.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wayland-util.h>
#include <wlr/interfaces/wlr_buffer.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/util/box.h>

enum { TOP, BOTTOM, LEFT, RIGHT, STRIPS, DECK=STRIPS, BUFFERS };
enum { CUT=9, CORNER_ARM=17, FOCUS_DASH=6, BUTTON_GAP=5, BUTTON_EDGE=14,
	BUTTON_MIN=14, BUTTON_MAX=25, CONTROL_CENTER_Y=22 };
struct point { double x,y; };

struct chrome_pixels {
	struct wlr_buffer buffer;
	cairo_surface_t *image;
};

struct chrome_strip {
	struct wlr_scene_buffer *scene;
	struct wlr_box box;
	int pixels_w,pixels_h;
};

// The deck's player, copied from the last window_chrome_media call.
struct chrome_media {
	bool shown,playing;
	unsigned caps;
	char *title,*artist;
	unsigned position,length;
	long long sampled;
	cairo_surface_t *art;
	unsigned char levels[WINDOW_MEDIA_BANDS];
	int level_count;
	// Smoothed sub-bass and kick lift from the Panel, 0-1.
	double bass,kick;
	// Main artwork colour for the glass tint, when the artwork has one.
	unsigned tint;
	bool tinted;
	// Seek-line pointer fraction, or -1; a drag moves the playhead.
	double pointer;
	bool dragging;
	unsigned volume;
	bool muted;
	long long volume_until,flash_until;
	int flash;
};

struct window_chrome {
	struct wlr_scene_tree *tree;
	// The four frame strips, then the deck, which repaints on its own.
	struct chrome_strip strips[BUFFERS];
	struct chrome_media media;
	int w,h;
	double scale;
	unsigned theme_generation;
	bool focused,float_action,floating,maximized,clipped,small_actions,minimize,resizable;
	bool pinned,transmit,header;
	char *title,*hints;
	struct wlr_box aperture;
};

static bool access_pixels(struct wlr_buffer *buffer,uint32_t flags,void **data,uint32_t *format,size_t *stride) {
	if (flags&WLR_BUFFER_DATA_PTR_ACCESS_WRITE) return false;
	const struct chrome_pixels *p=wl_container_of(buffer,p,buffer);
	*data=cairo_image_surface_get_data(p->image);
	*stride=cairo_image_surface_get_stride(p->image);
	*format=DRM_FORMAT_ARGB8888;
	return true;
}

static void end_pixels(struct wlr_buffer *unused) { (void)unused; }

static void free_pixels(struct wlr_buffer *buffer) {
	struct chrome_pixels *p=wl_container_of(buffer,p,buffer);
	cairo_surface_destroy(p->image);
	free(p);
}

static const struct wlr_buffer_impl pixel_impl={
	.destroy=free_pixels,.begin_data_ptr_access=access_pixels,.end_data_ptr_access=end_pixels,
};

static bool group_member(const struct window_chrome *c) {
	return c->small_actions && !c->minimize;
}

// A bezel-only frame leaves the title and window controls to the client's
// own header, so its top bezel matches the sides.
static int chrome_top(const struct window_chrome *c) {
	return c->header?WINDOW_CHROME_TOP:WINDOW_CHROME_EDGE;
}

// The footer gains the deck row while a player is shown.
static int chrome_bottom(const struct window_chrome *c) {
	return WINDOW_CHROME_BOTTOM+(c->media.shown?WINDOW_MEDIA_DECK:0);
}

static int first_control(const struct window_chrome *c) {
	return c->small_actions?(c->minimize?2:1):c->float_action?0:1;
}

static struct wlr_box control(const struct window_chrome *c,int index) {
	const int first=first_control(c);
	if(!c->header || index<first) return (struct wlr_box){0};
	int count=4-first,position=index-first;
	if(group_member(c)) {
		if(index==2)return (struct wlr_box){0};
		count=2;
		position=index==3?1:0;
	}
	const int gap=(count-1)*BUTTON_GAP;
	const int room=c->w-2*BUTTON_EDGE-gap;
	if(room<count*BUTTON_MIN) return (struct wlr_box){0};
	const int cap=room/count,size=cap<BUTTON_MAX?cap:BUTTON_MAX;
	const int base=c->w-BUTTON_EDGE-count*size-gap;
	return (struct wlr_box){base+position*(size+BUTTON_GAP),
		CONTROL_CENTER_Y-size/2,size,size};
}

static void contour(const struct window_chrome *c,struct point p[8]) {
	const double w=c->w,h=c->h,k=group_member(c)?6:CUT;
	const struct point points[]={
		{.75,k+.75},{k+.75,.75},{w-k-.75,.75},{w-.75,k+.75},
		{w-.75,h-k-.75},{w-k-.75,h-.75},{k+.75,h-.75},{.75,h-k-.75},
	};
	memcpy(p,points,sizeof(points));
}

static void path(cairo_t *cr,const struct point *p,size_t n) {
	cairo_new_path(cr);
	cairo_move_to(cr,p[0].x,p[0].y);
	for (size_t i=1;i<n;i++) cairo_line_to(cr,p[i].x,p[i].y);
	cairo_close_path(cr);
}

static void button(cairo_t *cr,struct wlr_box b,int which,bool focused,bool active) {
	if (!b.width) return;
	const bool key=shell.machined;
	if(key) {
		// A dark action key seated in the title plate's milled bank.
		cairo_pattern_t *face=cairo_pattern_create_linear(0,b.y,0,b.y+b.height);
		shell_stop(face,0,shell_mix(shell.header,SHELL_WHITE,.08),1);
		shell_stop(face,1,shell_mix(shell.header,SHELL_BLACK,.22),1);
		cairo_rectangle(cr,b.x,b.y,b.width,b.height);
		cairo_set_source(cr,face);
		cairo_fill(cr);
		cairo_pattern_destroy(face);
		cairo_rectangle(cr,b.x,b.y,b.width,1);
		cairo_set_source_rgba(cr,1,1,1,.2);
		cairo_fill(cr);
	}
	if(active) {
		const double x=b.x+2,y=b.y+2,w=b.width-4,h=b.height-4,k=3;
		const struct point p[]={{x+k,y},{x+w-k,y},{x+w,y+k},{x+w,y+h-k},
			{x+w-k,y+h},{x+k,y+h},{x,y+h-k},{x,y+k}};
		path(cr,p,sizeof(p)/sizeof(p[0]));
		shell_ink(cr,shell.focus,focused?.24:.15);
		cairo_fill(cr);
	}

	cairo_save(cr);
	cairo_translate(cr,b.x+b.width*.5,b.y+b.height*.5);
	cairo_scale(cr,(b.width-1)/22.,(b.height-1)/22.);
	shell_ink(cr,key?shell.header_ink:focused?shell.active_ink:shell.header_ink,1);
	cairo_set_line_width(cr,1.25);
	cairo_set_line_cap(cr,CAIRO_LINE_CAP_SQUARE);
	cairo_set_line_join(cr,CAIRO_LINE_JOIN_MITER);
	if (which==0 && !active) {
		cairo_move_to(cr,1,-6);cairo_line_to(cr,6,-6);cairo_line_to(cr,6,-1);
		cairo_move_to(cr,6,-6);cairo_line_to(cr,-2,2);
		cairo_move_to(cr,-.5,-5.5);cairo_line_to(cr,-6,-5.5);cairo_line_to(cr,-6,6);
		cairo_line_to(cr,5.5,6);cairo_line_to(cr,5.5,.5);
	} else if (which==0) {
		cairo_move_to(cr,5,-5);cairo_line_to(cr,-1,1);
		cairo_move_to(cr,-1,-3);cairo_line_to(cr,-1,1);cairo_line_to(cr,3,1);
		cairo_move_to(cr,-1,-6);cairo_line_to(cr,-6,-6);cairo_line_to(cr,-6,6);
		cairo_line_to(cr,6,6);cairo_line_to(cr,6,1);
	} else if (which==1 && active) {
		cairo_rectangle(cr,-6,-3,9,9);
		cairo_move_to(cr,-3,-3);cairo_line_to(cr,-3,-6);cairo_line_to(cr,6,-6);
		cairo_line_to(cr,6,3);cairo_line_to(cr,3,3);
	} else if (which==1) {
		cairo_rectangle(cr,-5,-5,10,10);
	} else if(which==2) {
		cairo_move_to(cr,-5,2);cairo_line_to(cr,5,2);
	} else {
		cairo_move_to(cr,-4,-4);cairo_line_to(cr,4,4);
		cairo_move_to(cr,-4,4);cairo_line_to(cr,4,-4);
	}
	cairo_stroke(cr);
	cairo_restore(cr);
}

static int title_end(const struct window_chrome *c) {
	const struct wlr_box first=control(c,first_control(c));
	return first.width?first.x-12:c->w-CUT-6;
}

// The reserve tone: Classic's warning amber; Atlas deepens it on light metal.
static unsigned transmit_ink(void) {return shell.machined?shell_mix(shell.danger,shell.warn,.45):shell.warn;}
static int transmit_badge(cairo_t *cr,const struct window_chrome *c,int x) {
	if(!c->transmit) return x;
	const double cx=x+6,cy=CONTROL_CENTER_Y;
	const unsigned ink=transmit_ink();
	if(shell.machined) {
		// A jewel set in the rim: dark socket, lit amber, one highlight.
		cairo_arc(cr,cx,cy,7.5,0,2*G_PI);shell_ink(cr,shell_mix(c->focused?shell.active_header:shell.header,SHELL_BLACK,.45),1);cairo_fill(cr);
	}
	cairo_pattern_t *glow=cairo_pattern_create_radial(cx,cy,0,cx,cy,9);
	shell_stop(glow,0,ink,.75);shell_stop(glow,1,ink,0);
	cairo_arc(cr,cx,cy,9,0,2*G_PI);cairo_set_source(cr,glow);cairo_fill(cr);cairo_pattern_destroy(glow);
	cairo_arc(cr,cx,cy,4.2,0,2*G_PI);shell_ink(cr,ink,1);cairo_fill(cr);
	if(shell.machined) {cairo_arc(cr,cx-1.4,cy-1.4,1.3,0,2*G_PI);cairo_set_source_rgba(cr,1,1,1,.75);cairo_fill(cr);}
	PangoLayout *layout=pango_cairo_create_layout(cr);
	PangoFontDescription *font=pango_font_description_new();
	pango_font_description_set_family(font,shell_ui_font);
	pango_font_description_set_weight(font,PANGO_WEIGHT_SEMIBOLD);
	pango_font_description_set_absolute_size(font,10*PANGO_SCALE);
	pango_layout_set_font_description(layout,font);
	pango_layout_set_text(layout,"TX",-1);
	int tw,th;pango_layout_get_pixel_size(layout,&tw,&th);
	shell_ink(cr,shell.machined && c->focused?shell.primary:ink,1);
	cairo_move_to(cr,x+16,cy-th*.5);
	pango_cairo_show_layout(cr,layout);
	pango_font_description_free(font);
	g_object_unref(layout);
	return x+16+tw+10;
}
static void transmit_marks(cairo_t *cr,const struct window_chrome *c) {
	if(!c->transmit) return;
	const double in=3.4,cut=CUT-1,arm=26,w=c->w;
	cairo_move_to(cr,in,in+arm);cairo_line_to(cr,in,in+cut);cairo_line_to(cr,in+cut,in);cairo_line_to(cr,in+arm,in);
	cairo_move_to(cr,w-in-arm,in);cairo_line_to(cr,w-in-cut,in);cairo_line_to(cr,w-in,in+cut);cairo_line_to(cr,w-in,in+arm);
	shell_ink(cr,transmit_ink(),1);cairo_set_line_width(cr,2.6);cairo_set_line_join(cr,CAIRO_LINE_JOIN_MITER);cairo_stroke(cr);
}
// The bezel-only lamp sits on the top bezel's upper right, inside the
// corner mark, so the client header below stays untouched.
static void transmit_lamp(cairo_t *cr,const struct window_chrome *c) {
	if(!c->transmit) return;
	const unsigned ink=transmit_ink();
	PangoLayout *layout=pango_cairo_create_layout(cr);
	PangoFontDescription *font=pango_font_description_new();
	pango_font_description_set_family(font,shell_ui_font);
	pango_font_description_set_weight(font,PANGO_WEIGHT_SEMIBOLD);
	pango_font_description_set_absolute_size(font,8*PANGO_SCALE);
	pango_layout_set_font_description(layout,font);
	pango_layout_set_text(layout,"TX",-1);
	int tw,th;pango_layout_get_pixel_size(layout,&tw,&th);
	const double cy=WINDOW_CHROME_EDGE*.5,right=c->w-CORNER_ARM-10;
	const double cx=right-tw-7;
	if(cx-5>CORNER_ARM+60) {
		cairo_pattern_t *glow=cairo_pattern_create_radial(cx,cy,0,cx,cy,5);
		shell_stop(glow,0,ink,.7);shell_stop(glow,1,ink,0);
		cairo_arc(cr,cx,cy,5,0,2*G_PI);cairo_set_source(cr,glow);cairo_fill(cr);cairo_pattern_destroy(glow);
		cairo_arc(cr,cx,cy,2.4,0,2*G_PI);shell_ink(cr,ink,1);cairo_fill(cr);
		cairo_move_to(cr,right-tw,cy-th*.5);
		pango_cairo_show_layout(cr,layout);
	}
	pango_font_description_free(font);
	g_object_unref(layout);
}

static void title(cairo_t *cr,const struct window_chrome *c) {
	const int x=transmit_badge(cr,c,CUT+8);
	const int space=title_end(c)-x;
	if (space<12 || !c->title || !*c->title) return;
	gchar *valid=g_utf8_make_valid(c->title,-1),*line=g_strdup(valid);
	g_free(valid);
	for (char *cursor=line;*cursor;cursor++) if (*cursor=='\n'||*cursor=='\r'||*cursor=='\t') *cursor=' ';
	PangoLayout *layout=pango_cairo_create_layout(cr);
	PangoFontDescription *font=pango_font_description_new();
	pango_font_description_set_family(font,shell_ui_font);
	pango_font_description_set_weight(font,PANGO_WEIGHT_SEMIBOLD);
	pango_font_description_set_absolute_size(font,13*PANGO_SCALE);
	pango_layout_set_font_description(layout,font);
	pango_layout_set_single_paragraph_mode(layout,TRUE);
	pango_layout_set_width(layout,space*PANGO_SCALE);
	pango_layout_set_ellipsize(layout,PANGO_ELLIPSIZE_END);
	pango_layout_set_text(layout,line,-1);
	int height;
	pango_layout_get_pixel_size(layout,NULL,&height);
	if(shell.machined && c->focused) {
		// Engraved lettering catches light on its lower edge.
		cairo_set_source_rgba(cr,1,1,1,.6);
		cairo_move_to(cr,x,CONTROL_CENTER_Y-height*.5+1);
		pango_cairo_show_layout(cr,layout);
	}
	shell_ink(cr,c->focused?shell.active_ink:shell.header_ink,1);
	cairo_move_to(cr,x,CONTROL_CENTER_Y-height*.5);
	pango_cairo_show_layout(cr,layout);
	g_free(line);
	pango_font_description_free(font);
	g_object_unref(layout);
}

// Footer keycaps match the shell guides (see apps/panel/map-guide.c):
// a 17px chamfered cap with the chord, then its quiet action label.
enum { KEYCAP_H=17, KEYCAP_CUT=4, KEYCAP_MIN=19, KEYCAP_PAD=12,
	KEYCAP_LABEL_GAP=6, KEYCAP_ITEM_GAP=14 };

static void ink(cairo_t *cr,unsigned rgb) {
	cairo_set_source_rgb(cr,((rgb>>16)&255)/255.,((rgb>>8)&255)/255.,(rgb&255)/255.);
}

static void keycap(cairo_t *cr,double x,double y,double w) {
	const double i=.5,k=KEYCAP_CUT-i*(2-M_SQRT2);
	const double l=x+i,r=x+w-i,t=y+i,b=y+KEYCAP_H-i;
	const struct point p[]={{l+k,t},{r-k,t},{r,t+k},{r,b-k},{r-k,b},{l+k,b},{l,b-k},{l,t+k}};
	if(shell.machined) {
		shell_keycap(cr,x,y,w,KEYCAP_H);
		return;
	}
	path(cr,p,sizeof(p)/sizeof(p[0]));
	ink(cr,shell.metal);
	cairo_fill_preserve(cr);
	ink(cr,shell.edge);
	cairo_set_line_width(cr,1);
	cairo_stroke(cr);
}

static int text_width(PangoLayout *layout,const char *text) {
	int w;
	pango_layout_set_text(layout,text,-1);
	pango_layout_get_pixel_size(layout,&w,NULL);
	return w;
}

static void footer_hints(cairo_t *cr,const struct window_chrome *c) {
	if(!c->hints || !*c->hints) return;
	const int x0=CUT+8;
	const int right=c->w-(c->resizable?2*WINDOW_CHROME_EDGE:CUT+8);
	if(right-x0<KEYCAP_MIN) return;
	gchar *valid=g_utf8_make_valid(c->hints,-1);
	gchar **items=g_strsplit(valid,"|",8);
	g_free(valid);
	PangoLayout *layout=pango_cairo_create_layout(cr);
	PangoFontDescription *font=pango_font_description_new();
	pango_font_description_set_family(font,shell_ui_font);
	pango_font_description_set_weight(font,PANGO_WEIGHT_SEMIBOLD);
	pango_font_description_set_absolute_size(font,10*PANGO_SCALE);
	pango_layout_set_font_description(layout,font);
	pango_layout_set_single_paragraph_mode(layout,TRUE);
	int text_h;
	pango_layout_set_text(layout,"Ag",-1);
	pango_layout_get_pixel_size(layout,NULL,&text_h);
	// Center between the separator and the inner edge of the focused outline.
	const double y=c->h-WINDOW_CHROME_BOTTOM+floor((WINDOW_CHROME_BOTTOM-3-KEYCAP_H)*.5);
	int x=x0;
	// Drop whole instructions from the end rather than clipping a key.
	for(int i=0;items[i];i++) {
		char *split=strrchr(items[i],' ');
		if(!split) continue;
		*split='\0';
		const char *chord=items[i],*label=split+1;
		const int key_w=MAX(KEYCAP_MIN,text_width(layout,chord)+KEYCAP_PAD);
		const int label_w=text_width(layout,label);
		if(x+key_w+KEYCAP_LABEL_GAP+label_w>right) break;
		keycap(cr,x,y,key_w);
		ink(cr,shell.metal_ink);
		cairo_move_to(cr,x+(key_w-text_width(layout,chord))*.5,y+(KEYCAP_H-text_h)*.5);
		pango_cairo_show_layout(cr,layout);
		x+=key_w+KEYCAP_LABEL_GAP;
		ink(cr,shell.machined?shell.active_ink:shell.text);
		pango_layout_set_text(layout,label,-1);
		cairo_move_to(cr,x,y+(KEYCAP_H-text_h)*.5);
		pango_cairo_show_layout(cr,layout);
		x+=label_w+KEYCAP_ITEM_GAP;
	}
	g_strfreev(items);
	pango_font_description_free(font);
	g_object_unref(layout);
}

// Media deck: a glass display seated in the footer above the key guide.
// Pocket and controls share one layout for painting and hit testing.
enum { DECK_GAP=6, DECK_H=WINDOW_MEDIA_DECK-DECK_GAP, DECK_CUT=5, DECK_ART=26,
	DECK_BUTTON=24, DECK_BUTTON_GAP=2, DECK_SEEK_BAND=7, DECK_BAR_PITCH=9 };

struct deck_layout {
	int tier;
	struct wlr_box art,previous,toggle,next;
	double text_x,text_r,time_x,time_r,seek_l,seek_r;
	bool seek_line,seekable;
};

long long window_chrome_now_ms(void) {
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC,&t);
	return (long long)t.tv_sec*1000+t.tv_nsec/1000000;
}

// Frame-local box of the pocket, or zero when no deck is shown.
static struct wlr_box deck_box(const struct window_chrome *c) {
	if(!c->media.shown) return (struct wlr_box){0};
	return (struct wlr_box){WINDOW_CHROME_EDGE,c->h-chrome_bottom(c)+DECK_GAP,
		c->w-2*WINDOW_CHROME_EDGE,DECK_H};
}

// Deck-local layout. Narrow decks drop the time, then the artwork, artist and
// skip keys, then the title; play or pause always stays.
static struct deck_layout deck_layout(const struct chrome_media *m,int width) {
	struct deck_layout l={0};
	l.tier=width>=360?3:width>=250?2:width>=150?1:0;
	double right=width-6;
	if(l.tier>=3 && m->length) {
		const double slot=m->length>=3600000?94:72;
		l.time_r=right;l.time_x=right-slot;right=l.time_x-6;
	}
	const int y=(DECK_H-DECK_BUTTON)/2-1;
	const int buttons=l.tier>=2?3:1;
	int x=(int)right-buttons*DECK_BUTTON-(buttons-1)*DECK_BUTTON_GAP;
	if(buttons==3) {
		l.previous=(struct wlr_box){x,y,DECK_BUTTON,DECK_BUTTON};x+=DECK_BUTTON+DECK_BUTTON_GAP;
		l.toggle=(struct wlr_box){x,y,DECK_BUTTON,DECK_BUTTON};x+=DECK_BUTTON+DECK_BUTTON_GAP;
		l.next=(struct wlr_box){x,y,DECK_BUTTON,DECK_BUTTON};
	} else l.toggle=(struct wlr_box){x,y,DECK_BUTTON,DECK_BUTTON};
	if(l.tier>=2) l.art=(struct wlr_box){4,(DECK_H-DECK_ART)/2,DECK_ART,DECK_ART};
	l.text_x=l.tier>=2?4+DECK_ART+8:8;
	l.text_r=(buttons==3?l.previous.x:l.toggle.x)-8;
	if(l.tier==0) l.text_r=l.text_x;
	l.seek_line=l.tier>=1 && m->length>0;
	l.seekable=l.seek_line && (m->caps&WINDOW_MEDIA_CAN_SEEK);
	l.seek_l=l.text_x;l.seek_r=width-6;
	return l;
}

static unsigned deck_position(const struct chrome_media *m) {
	long long p=m->position;
	if(m->playing) p+=window_chrome_now_ms()-m->sampled;
	if(p<0) p=0;
	if(m->length && p>m->length) p=m->length;
	return (unsigned)p;
}

static void deck_time(char *out,size_t size,unsigned ms) {
	const unsigned s=ms/1000;
	if(s>=3600) snprintf(out,size,"%u:%02u:%02u",s/3600,s/60%60,s%60);
	else snprintf(out,size,"%u:%02u",s/60,s%60);
}

static PangoLayout *deck_text(cairo_t *cr,double size,bool semibold) {
	PangoLayout *layout=pango_cairo_create_layout(cr);
	PangoFontDescription *font=pango_font_description_new();
	pango_font_description_set_family(font,shell_ui_font);
	pango_font_description_set_weight(font,semibold?PANGO_WEIGHT_SEMIBOLD:PANGO_WEIGHT_NORMAL);
	pango_font_description_set_absolute_size(font,size*PANGO_SCALE);
	pango_layout_set_font_description(layout,font);
	pango_layout_set_single_paragraph_mode(layout,TRUE);
	pango_layout_set_ellipsize(layout,PANGO_ELLIPSIZE_END);
	pango_font_description_free(font);
	return layout;
}

static void deck_glyph(cairo_t *cr,struct wlr_box b,int which,bool playing) {
	const double x=b.x+b.width*.5,y=b.y+b.height*.5;
	cairo_new_path(cr);
	if(which==WINDOW_CHROME_MEDIA_TOGGLE && playing) {
		cairo_rectangle(cr,x-4,y-5,2.6,10);
		cairo_rectangle(cr,x+1.4,y-5,2.6,10);
	} else if(which==WINDOW_CHROME_MEDIA_TOGGLE) {
		cairo_move_to(cr,x-3.5,y-5.5);cairo_line_to(cr,x+5,y);cairo_line_to(cr,x-3.5,y+5.5);
		cairo_close_path(cr);
	} else {
		// Skip keys: a bar and a triangle, mirrored for previous.
		const double d=which==WINDOW_CHROME_MEDIA_NEXT?1:-1;
		cairo_rectangle(cr,d>0?x+3.2:x-4.6,y-5,1.4,10);
		cairo_move_to(cr,x-4*d,y-5);cairo_line_to(cr,x+3*d,y);cairo_line_to(cr,x-4*d,y+5);
		cairo_close_path(cr);
	}
	cairo_fill(cr);
}

static void draw_deck(cairo_t *cr,const struct window_chrome *c,int width) {
	const struct chrome_media *m=&c->media;
	const struct deck_layout l=deck_layout(m,width);
	struct shell_point glass[8];
	shell_octagon(glass,0,0,width,DECK_H,DECK_CUT);
	// The artwork's colour washes the glass; the seek line and keys keep the
	// signal colour.
	const unsigned glass_ink=m->tinted?shell_mix(shell.glass,m->tint,.14):shell.glass;
	const unsigned played=m->tinted?shell_mix(m->tint,0xffffff,.25):shell.focus;
	const long long now=window_chrome_now_ms();
	if(shell.machined) shell_well(cr,glass,8,glass_ink,true,false);
	else {
		shell_contour(cr,glass,8,0);
		shell_ink(cr,glass_ink,.94);
		cairo_fill(cr);
		shell_contour(cr,glass,8,.5);
		shell_ink(cr,shell.edge,.6);
		cairo_set_line_width(cr,1);
		cairo_stroke(cr);
	}
	cairo_save(cr);
	shell_contour(cr,glass,8,1);
	cairo_clip(cr);
	const unsigned position=deck_position(m);
	const bool aiming=l.seekable && m->pointer>=0;
	const double head=l.seek_l+(aiming && m->dragging?(l.seek_r-l.seek_l)*m->pointer:
		m->length?(l.seek_r-l.seek_l)*position/(double)m->length:0);
	// Sub-bass lights the floor of the glass, faded at both ends as in the tray.
	if(m->level_count>1 && l.tier>=1 && m->bass>.01) {
		const unsigned glow=m->tinted?shell_mix(m->tint,0xffffff,.2):shell.focus;
		const double r=((glow>>16)&255)/255.,g=((glow>>8)&255)/255.,b=(glow&255)/255.,a=.05+.17*m->bass;
		cairo_pattern_t *floor=cairo_pattern_create_linear(0,DECK_H,0,DECK_H*.25);
		cairo_pattern_add_color_stop_rgba(floor,0,r,g,b,a);
		cairo_pattern_add_color_stop_rgba(floor,1,r,g,b,0);
		cairo_pattern_t *ends=cairo_pattern_create_linear(l.text_x,0,l.seek_r,0);
		cairo_pattern_add_color_stop_rgba(ends,0,0,0,0,0);
		cairo_pattern_add_color_stop_rgba(ends,.12,0,0,0,1);
		cairo_pattern_add_color_stop_rgba(ends,.88,0,0,0,1);
		cairo_pattern_add_color_stop_rgba(ends,1,0,0,0,0);
		cairo_set_source(cr,floor);
		cairo_mask(cr,ends);
		cairo_pattern_destroy(ends);cairo_pattern_destroy(floor);
	}
	// The spectrum paints faintly behind the labels; bars before the playhead
	// are brighter, as in the Panel tray.
	// Bars keep a fixed pitch, like the Panel tray, and interpolate the bands
	// across the deck, so a wide window gets more bars rather than wider gaps.
	if(m->level_count>1 && l.tier>=1) {
		const double span=l.seek_r-l.text_x,base=DECK_H-6;
		const int columns=MAX(m->level_count,(int)(span/DECK_BAR_PITCH));
		const double pitch=span/columns,bar=MAX(2.,round(pitch*.6));
		for(int pass=0;pass<2;pass++) {
			bool any=false;
			cairo_new_path(cr);
			for(int c=0;c<columns;c++) {
				const double x=round(l.text_x+c*pitch+(pitch-bar)*.5);
				if(pass!=(l.seek_line && x+bar*.5<head)) continue;
				const double band=c*(m->level_count-1.)/(columns>1?columns-1.:1.);
				const int i=MIN(m->level_count-2,(int)band);
				const double f=band-i,low=1-band/(m->level_count-1.);
				// A kick briefly lifts the low bars.
				const double level=fmin(1,(m->levels[i]*(1-f)+m->levels[i+1]*f)/255.+m->kick*.4*low*low);
				const double h=round(level*(DECK_H-10));
				if(h<1) continue;
				cairo_rectangle(cr,x,base-h,bar,h);
				any=true;
			}
			if(!any) continue;
			shell_ink(cr,pass?played:shell.text,pass?.30:.13);
			cairo_fill(cr);
		}
	}
	if(l.art.width) {
		struct shell_point frame[8];
		shell_octagon(frame,l.art.x,l.art.y,l.art.width,l.art.height,3);
		cairo_save(cr);
		shell_contour(cr,frame,8,0);
		cairo_clip(cr);
		if(m->art) {
			const int iw=cairo_image_surface_get_width(m->art),ih=cairo_image_surface_get_height(m->art);
			const double k=fmax((double)l.art.width/iw,(double)l.art.height/ih);
			cairo_translate(cr,l.art.x+(l.art.width-iw*k)*.5,l.art.y+(l.art.height-ih*k)*.5);
			cairo_scale(cr,k,k);
			cairo_set_source_surface(cr,m->art,0,0);
			cairo_pattern_set_filter(cairo_get_source(cr),CAIRO_FILTER_GOOD);
			cairo_paint(cr);
		} else {
			// Placeholder disc when the source has no artwork.
			shell_ink(cr,shell_mix(shell.glass,shell.text,.12),1);
			cairo_paint(cr);
			const double cx=l.art.x+l.art.width*.5,cy=l.art.y+l.art.height*.5;
			cairo_new_sub_path(cr);cairo_arc(cr,cx,cy,8.5,0,2*M_PI);
			cairo_new_sub_path(cr);cairo_arc(cr,cx,cy,2,0,2*M_PI);
			shell_ink(cr,shell.text,.45);
			cairo_set_line_width(cr,1);
			cairo_stroke(cr);
		}
		cairo_restore(cr);
	}
	if(l.tier>=1 && l.text_r-l.text_x>12) {
		const bool second=l.tier>=3 && m->artist && *m->artist;
		PangoLayout *title=deck_text(cr,11,true);
		pango_layout_set_width(title,(int)((l.text_r-l.text_x)*PANGO_SCALE));
		pango_layout_set_text(title,m->title&&*m->title?m->title:"Now Playing",-1);
		int th;
		pango_layout_get_pixel_size(title,NULL,&th);
		shell_ink(cr,shell.text,1);
		cairo_move_to(cr,l.text_x,second?DECK_H*.5-th+1:(DECK_H-th)*.5-1);
		pango_cairo_show_layout(cr,title);
		g_object_unref(title);
		if(second) {
			PangoLayout *artist=deck_text(cr,9.5,false);
			pango_layout_set_width(artist,(int)((l.text_r-l.text_x)*PANGO_SCALE));
			pango_layout_set_text(artist,m->artist,-1);
			shell_ink(cr,shell.text,.62);
			cairo_move_to(cr,l.text_x,DECK_H*.5);
			pango_cairo_show_layout(cr,artist);
			g_object_unref(artist);
		}
	}
	const struct { struct wlr_box box; int which; unsigned cap; } keys[]={
		{l.previous,WINDOW_CHROME_MEDIA_PREVIOUS,WINDOW_MEDIA_CAN_PREVIOUS},
		{l.toggle,WINDOW_CHROME_MEDIA_TOGGLE,WINDOW_MEDIA_CAN_TOGGLE},
		{l.next,WINDOW_CHROME_MEDIA_NEXT,WINDOW_MEDIA_CAN_NEXT},
	};
	for(size_t i=0;i<3;i++) {
		if(!keys[i].box.width) continue;
		const bool on=m->caps&keys[i].cap;
		// A media key press briefly lights its deck key.
		if(on && m->flash==keys[i].which && now<m->flash_until) {
			struct shell_point lit[8];
			const struct wlr_box k=keys[i].box;
			shell_octagon(lit,k.x,k.y,k.width,k.height,4);
			shell_contour(cr,lit,8,0);
			shell_ink(cr,shell.text,.18);
			cairo_fill(cr);
		}
		// Play keeps its cyan glyph; the skip keys use the display ink.
		shell_ink(cr,keys[i].which==WINDOW_CHROME_MEDIA_TOGGLE?shell.focus:shell.text,on?1:.35);
		deck_glyph(cr,keys[i].box,keys[i].which,m->playing);
	}
	if(l.time_r>l.time_x) {
		// After a wheel step the time readout shows the volume for a moment.
		const bool volume=now<m->volume_until;
		char elapsed[16],total[16],text[40];
		deck_time(elapsed,sizeof elapsed,aiming && m->dragging?(unsigned)(m->pointer*m->length):position);
		deck_time(total,sizeof total,m->length);
		if(volume && m->muted) snprintf(text,sizeof text,"MUTED");
		else if(volume) snprintf(text,sizeof text,"VOL %u%%",m->volume);
		else snprintf(text,sizeof text,"%s / %s",elapsed,total);
		PangoLayout *time=deck_text(cr,10,true);
		pango_layout_set_text(time,text,-1);
		int tw,th;
		pango_layout_get_pixel_size(time,&tw,&th);
		if(volume) shell_ink(cr,shell.focus,1);
		else shell_ink(cr,shell.text,.85);
		cairo_move_to(cr,l.time_r-tw,(DECK_H-th)*.5-1);
		pango_cairo_show_layout(cr,time);
		g_object_unref(time);
		if(volume && !m->muted) {
			const double span=l.time_r-l.time_x,level=fmin(m->volume,100)/100.;
			cairo_rectangle(cr,l.time_r-span,DECK_H*.5+th*.5+1,span*level,1);
			shell_ink(cr,shell.focus,.8);
			cairo_fill(cr);
		}
	}
	if(l.seek_line) {
		const double y=DECK_H-3.5;
		cairo_rectangle(cr,l.seek_l,y-.5,l.seek_r-l.seek_l,1);
		shell_ink(cr,shell.text,.22);
		cairo_fill(cr);
		cairo_rectangle(cr,l.seek_l,y-.5,head-l.seek_l,1);
		shell_ink(cr,shell.focus,1);
		cairo_fill(cr);
		if(l.seekable) {
			// The playhead is a 45° diamond, as in the Panel tray.
			cairo_move_to(cr,head,y-3);cairo_line_to(cr,head+3,y);
			cairo_line_to(cr,head,y+3);cairo_line_to(cr,head-3,y);
			cairo_close_path(cr);
			cairo_fill(cr);
		}
		// Hover marks the target with a tick and a time chip above the
		// pointer; a drag keeps the chip with the playhead.
		if(aiming) {
			const double x=l.seek_l+(l.seek_r-l.seek_l)*m->pointer;
			if(!m->dragging) {
				cairo_rectangle(cr,round(x)-.5,y-3.5,1,7);
				shell_ink(cr,shell.text,.9);
				cairo_fill(cr);
			}
			char text[16];
			deck_time(text,sizeof text,(unsigned)(m->pointer*m->length));
			PangoLayout *chip=deck_text(cr,9.5,true);
			pango_layout_set_text(chip,text,-1);
			int tw,th;
			pango_layout_get_pixel_size(chip,&tw,&th);
			const double cw=tw+10,ch=14,cy=DECK_H-10-ch;
			const double cx=fmax(l.seek_l,fmin(l.seek_r-cw,x-cw*.5));
			struct shell_point plate[8];
			shell_octagon(plate,cx,cy,cw,ch,3);
			shell_contour(cr,plate,8,0);
			shell_ink(cr,shell_mix(glass_ink,0x000000,.55),1);
			cairo_fill_preserve(cr);
			shell_ink(cr,shell.focus,1);
			cairo_set_line_width(cr,1);
			cairo_stroke(cr);
			cairo_move_to(cr,cx+5,cy+(ch-th)*.5);
			pango_cairo_show_layout(cr,chip);
			g_object_unref(chip);
		}
	}
	cairo_restore(cr);
}

// The milled collar that seats the deck, drawn with the footer metal.
static void deck_recess(cairo_t *cr,const struct window_chrome *c) {
	const struct wlr_box b=deck_box(c);
	if(!b.width) return;
	struct shell_point p[8];
	shell_octagon(p,b.x,b.y,b.width,b.height,DECK_CUT);
	if(shell.machined) {
		const unsigned base=c->focused?shell.active_header:shell.header;
		shell_bevel(cr,p,8,-1.6,0,base,true,.7,.5);
	} else {
		shell_contour(cr,p,8,-.5);
		shell_ink(cr,shell.edge,group_member(c)?.3:.45);
		cairo_set_line_width(cr,1);
		cairo_stroke(cr);
	}
}

static void dash_edge(cairo_t *cr,double x,double y,double dx,double dy,double length) {
	const double dash=FOCUS_DASH;
	const int count=(int)floor((length-dash)/(2*dash));
	if(count<1) return;
	// Center complete dashes and leave a gap at each solid corner arm.
	const double span=(2*count-1)*dash;
	const double start=(length-span)/2;
	cairo_move_to(cr,x+dx*start,y+dy*start);
	cairo_rel_line_to(cr,dx*span,dy*span);
}

// Machined frames inlay their focus marks in the rim: four corners and centred
// dashes on each edge. An unfocused frame carries none.
static void draw_focus_inlay(cairo_t *cr,const struct window_chrome *c) {
	const bool member=group_member(c);
	const double cut=member?6:CUT,arm=member?12:CORNER_ARM,in=3.4;
	for(int y=0;y<2;y++) for(int x=0;x<2;x++) {
		cairo_save(cr);
		cairo_translate(cr,x?c->w-in:in,y?c->h-in:in);
		cairo_scale(cr,x?-1:1,y?-1:1);
		cairo_move_to(cr,0,arm);
		cairo_line_to(cr,0,cut);
		cairo_line_to(cr,cut,0);
		cairo_line_to(cr,arm,0);
		cairo_restore(cr);
	}
	cairo_set_line_join(cr,CAIRO_LINE_JOIN_MITER);
	cairo_set_line_cap(cr,CAIRO_LINE_CAP_BUTT);
	cairo_set_line_width(cr,2.25);
	shell_ink(cr,shell.focus_metal,1);
	cairo_stroke(cr);
	for(int side=0;side<4;side++) {
		const bool vertical=side>=2;
		const double length=vertical?c->h:c->w,room=length-2*(in+arm+6);
		int n=vertical?3:5;
		while(n>1 && (n-1)*12+6>room) n-=2;
		if(room<6) continue;
		for(int i=0;i<n;i++) {
			const double start=length/2+(i-(n-1)/2.)*12-3;
			if(vertical) cairo_rectangle(cr,(side==2?in:c->w-in)-1.1,start,2.2,6);
			else cairo_rectangle(cr,start,(side==0?in:c->h-in)-1.1,6,2.2);
		}
	}
	cairo_fill(cr);
}

// The milled pocket that holds the title actions, cut into the frame's own metal.
static void action_bank(cairo_t *cr,const struct window_chrome *c,unsigned base) {
	struct wlr_box first={0},last={0};
	for(int i=0;i<4;i++) {
		const struct wlr_box b=control(c,i);
		if(!b.width) continue;
		if(!first.width) first=b;
		last=b;
	}
	if(!first.width) return;
	struct shell_point p[8];
	shell_octagon(p,first.x-2,first.y-2,last.x+last.width-first.x+4,first.height+4,3);
	shell_bevel(cr,p,8,-1.4,0,base,true,.7,.5);
	shell_contour(cr,p,8,0);
	shell_ink(cr,shell_mix(shell.header,SHELL_BLACK,.55),1);
	cairo_fill(cr);
}

static void draw_outline(cairo_t *cr,const struct window_chrome *c) {
	// A focused frame whose header tone already differs needs no focus marks.
	const bool marked=c->focused && shell.active_header==shell.header;
	if(shell.machined) {
		if(marked) draw_focus_inlay(cr,c);
		return;
	}
	const bool member=group_member(c);
	const double cut=member?6:CUT;
	const double arm=member?12:CORNER_ARM;
	// Keep the whole stroke inside the 12px chrome edge.
	const double line=marked?2.25:1.5;
	const double dt=line/2+.6;
	for(int y=0;y<2;y++) for(int x=0;x<2;x++) {
		cairo_save(cr);
		cairo_translate(cr,x?c->w-dt:dt,y?c->h-dt:dt);
		cairo_scale(cr,x?-1:1,y?-1:1);
		cairo_move_to(cr,0,arm);
		cairo_line_to(cr,0,cut);
		cairo_line_to(cr,cut,0);
		cairo_line_to(cr,arm,0);
		cairo_restore(cr);
	}
	cairo_set_line_join(cr,CAIRO_LINE_JOIN_MITER);
	cairo_set_line_cap(cr,CAIRO_LINE_CAP_BUTT);
	cairo_set_line_width(cr,line);
	const double alpha=marked?(member?.61:.96):(member?.30:.48);
	shell_ink(cr,marked?shell.focus:shell.member_edge,alpha);
	cairo_stroke(cr);
	if(!marked) return;

	const double inset=dt+arm;
	const double pattern[]={FOCUS_DASH,FOCUS_DASH};
	cairo_set_dash(cr,pattern,2,0);
	shell_ink(cr,shell.focus,alpha*.70);
	dash_edge(cr,inset,dt,1,0,c->w-2*inset);
	dash_edge(cr,inset,c->h-dt,1,0,c->w-2*inset);
	dash_edge(cr,dt,inset,0,1,c->h-2*inset);
	dash_edge(cr,c->w-dt,inset,0,1,c->h-2*inset);
	cairo_stroke(cr);
	cairo_set_dash(cr,NULL,0,0);
}

static void render(cairo_t *cr,struct window_chrome *c,int strip) {
	const bool member=group_member(c);
	struct point p[8];
	contour(c,p);
	path(cr,p,8);
	cairo_save(cr);
	cairo_clip(cr);
	// Members show the shared Group backdrop through their bezels.
	if(shell.machined) {
		// One machined rim around the client. The focused frame is the lit title
		// metal; an unfocused one is the flat inactive header tone.
		const unsigned base=c->focused?shell.active_header:shell.header;
		struct shell_point outer[8],open[4];
		shell_octagon(outer,.75,.75,c->w-1.5,c->h-1.5,member?6:CUT);
		shell_box(open,WINDOW_CHROME_EDGE,chrome_top(c),c->w-2*WINDOW_CHROME_EDGE,
			c->h-chrome_top(c)-chrome_bottom(c));
		shell_metal(cr,outer,8,open,4,base,2.6,c->focused?0:SHELL_FLAT|SHELL_NO_GRAIN);
		// The opening's floor shows in the frame-owned padding around the client.
		shell_contour(cr,open,4,0);
		shell_ink(cr,shell.well,1);
		cairo_fill(cr);
		shell_inner_shadow(cr,open,4,3,.5);
		if(strip==TOP) action_bank(cr,c,base);
	} else if(!member) {
		shell_ink(cr,shell.well,.57);
		cairo_paint(cr);
		if((strip==TOP && c->header) || strip==BOTTOM) {
			double top=strip==TOP?0:c->h-chrome_bottom(c);
			int height=strip==TOP?WINDOW_CHROME_TOP:chrome_bottom(c);
			cairo_rectangle(cr,0,top,c->w,height);
			shell_ink(cr,c->focused?shell.active_header:shell.header,.42);
			cairo_fill(cr);
		}
	}
	if(shell.machined) {
		// The opening's own bevel separates the header and footer.
	} else if(strip==TOP && c->header) {
		shell_ink(cr,shell.edge,member?.35:.55);
		cairo_set_line_width(cr,.75);
		cairo_move_to(cr,WINDOW_CHROME_EDGE,WINDOW_CHROME_TOP-.5);
		cairo_line_to(cr,c->w-WINDOW_CHROME_EDGE,WINDOW_CHROME_TOP-.5);
		cairo_stroke(cr);
	} else if(strip==BOTTOM) {
		// The footer mirrors the header band and its separator, if any.
		const double top=c->h-chrome_bottom(c);
		shell_ink(cr,shell.edge,member?.35:.55);
		cairo_set_line_width(cr,.75);
		cairo_move_to(cr,WINDOW_CHROME_EDGE,top+.5);
		cairo_line_to(cr,c->w-WINDOW_CHROME_EDGE,top+.5);
		cairo_stroke(cr);
	}
	cairo_restore(cr);
	draw_outline(cr,c);
	if(strip==BOTTOM) {
		deck_recess(cr,c);
		footer_hints(cr,c);
		if(c->resizable) {
			if(shell.machined) shell_ink(cr,c->focused?shell.active_ink:shell.header_ink,.5);
			else shell_ink(cr,shell.focus,c->focused?.82:.55);
			cairo_set_line_width(cr,1.25);
			cairo_move_to(cr,c->w-20,c->h-7);
			cairo_line_to(cr,c->w-7,c->h-20);
			cairo_move_to(cr,c->w-14,c->h-7);
			cairo_line_to(cr,c->w-7,c->h-14);
			cairo_stroke(cr);
		}
	}
	if(strip!=TOP) return;
	if(c->pinned) {
		// Amber does not carry on light metal; the machined finish uses its primary.
		shell_ink(cr,shell.machined?shell.primary:shell.accent,1);
		cairo_set_line_width(cr,1.5);
		for(int x=24;x<60 && x+4<c->w-8;x+=6) {
			cairo_move_to(cr,x,8.5);
			cairo_line_to(cr,x+4,4.5);
		}
		cairo_stroke(cr);
	}
	if(c->header) {
		for(int i=0;i<4;i++) button(cr,control(c,i),i,c->focused,
			(i==0&&c->floating)||(i==1&&c->maximized));
		title(cr,c);
	} else transmit_lamp(cr,c);
	transmit_marks(cr,c);
}

static struct chrome_pixels *finish_pixels(cairo_t *cr,cairo_surface_t *img,int w,int h) {
	bool ok=cairo_status(cr)==CAIRO_STATUS_SUCCESS;
	cairo_destroy(cr);
	struct chrome_pixels *pixels=ok?calloc(1,sizeof(*pixels)):NULL;
	if (!pixels) {
		cairo_surface_destroy(img);
		return NULL;
	}
	pixels->image=img;
	cairo_surface_flush(img);
	wlr_buffer_init(&pixels->buffer,&pixel_impl,w,h);
	return pixels;
}

bool window_chrome_pin_tile(struct wlr_scene_buffer *scene,int width,int height,double scale,bool pinned) {
	int w=(int)ceil(width*scale),h=(int)ceil(height*scale);
	cairo_surface_t *image=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,w,h);
	cairo_t *cr=cairo_create(image);
	cairo_scale(cr,(double)w/width,(double)h/height);
	// The stroke is inset by half its width on the straight and diagonal edges.
	const double inset=.5,cut=WINDOW_PIN_TILE_CUT+inset*(sqrt(2.)-1.);
	const struct point contour[]={
		{cut,inset},{width-inset,inset},{width-inset,height-cut},
		{width-cut,height-inset},{inset,height-inset},{inset,cut},
	};
	path(cr,contour,6);
	shell_ink(cr,shell.glass,1);
	cairo_fill_preserve(cr);
	shell_ink(cr,shell.edge,1);
	cairo_set_line_width(cr,1);
	cairo_stroke(cr);
	// Steel cyan: amber is reserved for attention (HUD language, center-map-ui.md).
	shell_ink(cr,shell.accent,1);
	cairo_set_line_width(cr,1.35);
	for(int x=5;pinned && x<13 && x+2<width-1;x+=4) {
		cairo_move_to(cr,x,5);
		cairo_line_to(cr,x+2,3);
	}
	cairo_stroke(cr);
	struct chrome_pixels *pixels=finish_pixels(cr,image,w,h);
	if(!pixels) return false;
	wlr_scene_buffer_set_buffer(scene,&pixels->buffer);
	wlr_buffer_drop(&pixels->buffer);
	wlr_scene_buffer_set_dest_size(scene,width,height);
	return true;
}

enum { PICK_ARM=28, PICK_LINE=2, PICK_GAP=3, PICK_TAG_H=22, PICK_TAG_MAX=420, PICK_GUIDE_H=30 };

static PangoLayout *pick_layout(cairo_t *cr,int size) {
	PangoLayout *layout=pango_cairo_create_layout(cr);
	PangoFontDescription *font=pango_font_description_new();
	pango_font_description_set_family(font,shell_ui_font);
	pango_font_description_set_weight(font,PANGO_WEIGHT_SEMIBOLD);
	pango_font_description_set_absolute_size(font,size*PANGO_SCALE);
	pango_layout_set_font_description(layout,font);
	pango_layout_set_single_paragraph_mode(layout,TRUE);
	pango_font_description_free(font);
	return layout;
}

static void pick_guide(cairo_t *cr,int width,int bottom) {
	static const char *const items[][2]={{"Click","Pick"},{"Tab","Next window"},{"Esc","Cancel"}};
	PangoLayout *title=pick_layout(cr,12),*keys=pick_layout(cr,10);
	const char *heading="Pick a window to float";
	int th,kh,tw=text_width(title,heading);
	pango_layout_get_pixel_size(title,NULL,&th);
	pango_layout_set_text(keys,"Ag",-1);
	pango_layout_get_pixel_size(keys,NULL,&kh);
	int total=12+tw;
	int key_w[3],label_w[3];
	for(int i=0;i<3;i++) {
		key_w[i]=MAX(KEYCAP_MIN,text_width(keys,items[i][0])+KEYCAP_PAD);
		label_w[i]=text_width(title,items[i][1]);
		total+=KEYCAP_ITEM_GAP+key_w[i]+KEYCAP_LABEL_GAP+label_w[i];
	}
	total+=12;
	if(total>width-24) {g_object_unref(title);g_object_unref(keys);return;}
	const double x0=floor((width-total)*.5),y0=bottom-PICK_GUIDE_H,c=6;
	const struct point p[]={{x0+c,y0},{x0+total-c,y0},{x0+total,y0+c},{x0+total,y0+PICK_GUIDE_H-c},
		{x0+total-c,y0+PICK_GUIDE_H},{x0+c,y0+PICK_GUIDE_H},{x0,y0+PICK_GUIDE_H-c},{x0,y0+c}};
	path(cr,p,8);
	shell_ink(cr,shell.glass,.94);
	cairo_fill_preserve(cr);
	shell_ink(cr,shell.edge,.8);
	cairo_set_line_width(cr,1);
	cairo_stroke(cr);
	double x=x0+12;
	const double mid=y0+PICK_GUIDE_H*.5;
	shell_ink(cr,shell.text,1);
	pango_layout_set_text(title,heading,-1);
	cairo_move_to(cr,x,mid-th*.5);
	pango_cairo_show_layout(cr,title);
	x+=tw;
	for(int i=0;i<3;i++) {
		x+=KEYCAP_ITEM_GAP;
		keycap(cr,x,mid-KEYCAP_H*.5,key_w[i]);
		ink(cr,shell.metal_ink);
		pango_layout_set_text(keys,items[i][0],-1);
		cairo_move_to(cr,x+(key_w[i]-text_width(keys,items[i][0]))*.5,mid-kh*.5);
		pango_cairo_show_layout(cr,keys);
		x+=key_w[i]+KEYCAP_LABEL_GAP;
		shell_ink(cr,shell.text,1);
		pango_layout_set_text(title,items[i][1],-1);
		cairo_move_to(cr,x,mid-th*.5);
		pango_cairo_show_layout(cr,title);
		x+=label_w[i];
	}
	g_object_unref(title);
	g_object_unref(keys);
}

bool window_chrome_pick_overlay(struct wlr_scene_buffer *scene,int width,int height,double scale,
		struct wlr_box target,const char *label,int guide_bottom) {
	if(width<1 || height<1) return false;
	int w=(int)ceil(width*scale),h=(int)ceil(height*scale);
	cairo_surface_t *image=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,w,h);
	cairo_t *cr=cairo_create(image);
	cairo_scale(cr,(double)w/width,(double)h/height);
	const bool has=target.width>0 && target.height>0;
	// Dim the scene around the target; the target keeps its own pixels.
	cairo_rectangle(cr,0,0,width,height);
	if(has) cairo_rectangle(cr,target.x,target.y,target.width,target.height);
	cairo_set_fill_rule(cr,CAIRO_FILL_RULE_EVEN_ODD);
	cairo_set_source_rgba(cr,0,0,0,.45);
	cairo_fill(cr);
	cairo_set_fill_rule(cr,CAIRO_FILL_RULE_WINDING);
	if(has) {
		cairo_rectangle(cr,target.x,target.y,target.width,target.height);
		shell_ink(cr,shell.focus,.09);
		cairo_fill(cr);
		// Square lock-on brackets sit just outside the frame, unlike the 45°
		// focus corners and the pin stripes drawn on the frame itself.
		const double l=target.x-PICK_GAP+PICK_LINE*.5,t=target.y-PICK_GAP+PICK_LINE*.5;
		const double r=target.x+target.width+PICK_GAP-PICK_LINE*.5,b=target.y+target.height+PICK_GAP-PICK_LINE*.5;
		const double arm=MIN(PICK_ARM,MIN(target.width,target.height)*.4);
		cairo_move_to(cr,l,t+arm);cairo_line_to(cr,l,t);cairo_line_to(cr,l+arm,t);
		cairo_move_to(cr,r-arm,t);cairo_line_to(cr,r,t);cairo_line_to(cr,r,t+arm);
		cairo_move_to(cr,r,b-arm);cairo_line_to(cr,r,b);cairo_line_to(cr,r-arm,b);
		cairo_move_to(cr,l+arm,b);cairo_line_to(cr,l,b);cairo_line_to(cr,l,b-arm);
		shell_ink(cr,shell.focus,1);
		cairo_set_line_width(cr,PICK_LINE);
		cairo_set_line_cap(cr,CAIRO_LINE_CAP_SQUARE);
		cairo_stroke(cr);
		if(label && *label) {
			gchar *valid=g_utf8_make_valid(label,-1);
			for(char *cursor=valid;*cursor;cursor++) if(*cursor=='\n'||*cursor=='\r'||*cursor=='\t') *cursor=' ';
			PangoLayout *layout=pick_layout(cr,12);
			const int max_text=MAX(40,MIN(PICK_TAG_MAX,target.width+2*PICK_GAP)-30);
			pango_layout_set_width(layout,max_text*PANGO_SCALE);
			pango_layout_set_ellipsize(layout,PANGO_ELLIPSIZE_END);
			gchar *text=g_strconcat("⌖  ",valid,NULL);
			pango_layout_set_text(layout,text,-1);
			int tw,th;
			pango_layout_get_pixel_size(layout,&tw,&th);
			const double tag_w=tw+16,x0=target.x-PICK_GAP;
			const double y0=target.y-PICK_GAP-PICK_TAG_H>=4?target.y-PICK_GAP-PICK_TAG_H:target.y+4;
			const struct point p[]={{x0,y0},{x0+tag_w-6,y0},{x0+tag_w,y0+6},{x0+tag_w,y0+PICK_TAG_H},{x0,y0+PICK_TAG_H}};
			path(cr,p,5);
			shell_ink(cr,shell.focus,1);
			cairo_fill(cr);
			shell_ink(cr,shell.well,1);
			cairo_move_to(cr,x0+8,y0+(PICK_TAG_H-th)*.5);
			pango_cairo_show_layout(cr,layout);
			g_free(text);
			g_free(valid);
			g_object_unref(layout);
		}
	}
	pick_guide(cr,width,guide_bottom);
	struct chrome_pixels *pixels=finish_pixels(cr,image,w,h);
	if(!pixels) return false;
	wlr_scene_buffer_set_buffer(scene,&pixels->buffer);
	wlr_buffer_drop(&pixels->buffer);
	wlr_scene_buffer_set_dest_size(scene,width,height);
	return true;
}

enum { RETURN_CUT=8 };

struct window_return_preview {
	struct wlr_scene_tree *tree;
	struct wlr_scene_buffer *face,*image;
	int width,height;
	double scale;
	char *title;
	bool hovered;
};

static bool return_preview_accepts_input(struct wlr_scene_buffer *buffer,double *x,double *y) {
	const struct window_return_preview *preview=buffer->node.data;
	const double dx=fmin(*x,preview->width-*x);
	const double dy=fmin(*y,preview->height-*y);
	return dx+dy>=RETURN_CUT;
}

struct window_return_preview *window_return_preview_create(struct wlr_scene_tree *parent) {
	struct window_return_preview *preview=calloc(1,sizeof(*preview));
	if(!preview) return NULL;
	preview->tree=wlr_scene_tree_create(parent);
	if(preview->tree) {
		preview->face=wlr_scene_buffer_create(preview->tree,NULL);
		preview->image=wlr_scene_buffer_create(preview->tree,NULL);
	}
	if(!preview->face || !preview->image) {
		window_return_preview_destroy(preview);
		return NULL;
	}
	wlr_scene_node_lower_to_bottom(&preview->tree->node);
	wlr_scene_node_set_enabled(&preview->tree->node,false);
	preview->face->node.data=preview;
	preview->face->point_accepts_input=return_preview_accepts_input;
	return preview;
}

void window_return_preview_destroy(struct window_return_preview *preview) {
	if(!preview) return;
	if(preview->tree) wlr_scene_node_destroy(&preview->tree->node);
	free(preview->title);
	free(preview);
}

void window_return_preview_hide(struct window_return_preview *preview) {
	if(!preview || !preview->tree->node.enabled) return;
	wlr_scene_node_set_enabled(&preview->tree->node,false);
	if(preview->image->buffer) wlr_scene_buffer_set_buffer(preview->image,NULL);
}

bool window_return_preview_owns_node(const struct window_return_preview *preview,
		const struct wlr_scene_node *node) {
	return preview && node->parent==preview->tree;
}

static void return_preview_labels(cairo_t *cr,int width,int bottom,const char *title) {
	gchar *line=g_utf8_make_valid(title,-1);
	for(char *cursor=line;*cursor;cursor++)
		if(*cursor=='\n' || *cursor=='\r' || *cursor=='\t') *cursor=' ';
	PangoLayout *layout=pango_cairo_create_layout(cr);
	PangoFontDescription *font=pango_font_description_new();
	pango_font_description_set_family(font,shell_ui_font);
	pango_font_description_set_weight(font,PANGO_WEIGHT_SEMIBOLD);
	pango_font_description_set_absolute_size(font,13*PANGO_SCALE);
	pango_layout_set_font_description(layout,font);
	pango_layout_set_single_paragraph_mode(layout,TRUE);
	pango_layout_set_ellipsize(layout,PANGO_ELLIPSIZE_END);
	pango_layout_set_width(layout,(width-2*WINDOW_RETURN_PAD)*PANGO_SCALE);
	pango_layout_set_text(layout,line,-1);
	ink(cr,shell.text);
	cairo_move_to(cr,WINDOW_RETURN_PAD,bottom-WINDOW_RETURN_FOOTER+5);
	pango_cairo_show_layout(cr,layout);
	pango_font_description_set_absolute_size(font,11*PANGO_SCALE);
	pango_layout_set_font_description(layout,font);
	pango_layout_set_text(layout,"Return to maximized ↗",-1);
	ink(cr,shell.focus);
	cairo_move_to(cr,WINDOW_RETURN_PAD,bottom-WINDOW_RETURN_FOOTER+22);
	pango_cairo_show_layout(cr,layout);
	pango_font_description_free(font);
	g_object_unref(layout);
	g_free(line);
}

static struct chrome_pixels *draw_return_preview(int width,int height,double scale,
		const char *title,bool hovered) {
	const int w=ceil(width*scale),h=ceil(height*scale);
	cairo_surface_t *image=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,w,h);
	cairo_t *cr=cairo_create(image);
	cairo_scale(cr,(double)w/width,(double)h/height);
	const double left=.5,top=.5,right=width-.5,bottom=height-.5;
	const double cut=RETURN_CUT-.5*(2-M_SQRT2);
	const struct point points[]={
		{left+cut,top},{right-cut,top},{right,top+cut},{right,bottom-cut},
		{right-cut,bottom},{left+cut,bottom},{left,bottom-cut},{left,top+cut},
	};
	path(cr,points,sizeof(points)/sizeof(points[0]));
	shell_ink(cr,shell.glass,.96);
	cairo_fill_preserve(cr);
	ink(cr,hovered?shell.focus:shell.edge);
	cairo_set_line_width(cr,1);
	cairo_stroke(cr);
	const int pad=WINDOW_RETURN_PAD;
	ink(cr,shell.header);
	cairo_rectangle(cr,pad,pad,width-2*pad,height-pad-WINDOW_RETURN_FOOTER);
	cairo_fill(cr);
	return_preview_labels(cr,width,height,title);
	return finish_pixels(cr,image,w,h);
}

struct wlr_scene_buffer *window_return_preview_place(struct window_return_preview *preview,
		const struct wlr_box *box,double scale,const char *title,bool hovered) {
	if(!preview) return NULL;
	if(preview->width!=box->width || preview->height!=box->height ||
			preview->scale!=scale || preview->hovered!=hovered ||
			!preview->title || strncmp(preview->title,title,4096)!=0) {
		char *name=strndup(title,4096);
		if(!name) return NULL;
		struct chrome_pixels *pixels=draw_return_preview(box->width,box->height,scale,name,hovered);
		if(!pixels) {
			free(name);
			return NULL;
		}
		wlr_scene_buffer_set_buffer(preview->face,&pixels->buffer);
		wlr_buffer_drop(&pixels->buffer);
		wlr_scene_buffer_set_dest_size(preview->face,box->width,box->height);
		free(preview->title);
		preview->title=name;
		preview->width=box->width;
		preview->height=box->height;
		preview->scale=scale;
		preview->hovered=hovered;
	}
	wlr_scene_node_set_position(&preview->tree->node,box->x,box->y);
	wlr_scene_node_set_enabled(&preview->tree->node,true);
	return preview->image;
}

static struct chrome_pixels *draw_strip(struct window_chrome *c,struct wlr_box box,int slot) {
	int w=(int)ceil(box.width*c->scale),h=(int)ceil(box.height*c->scale);
	cairo_surface_t *img=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,w,h);
	cairo_t *cr=cairo_create(img);
	cairo_scale(cr,(double)w/box.width,(double)h/box.height);
	cairo_translate(cr,-box.x,-box.y);
	render(cr,c,slot);
	return finish_pixels(cr,img,w,h);
}

static bool inside(struct wlr_box b,double x,double y) {
	return b.width>0 && b.height>0 && x>=b.x && y>=b.y && x<b.x+b.width && y<b.y+b.height;
}

static bool painted(const struct window_chrome *c,double x,double y) {
	for (int i=0;i<4;i++) if (inside(control(c,i),x,y)) return true;
	struct point p[8];
	contour(c,p);
	const size_t n=8;
	bool yes=false;
	for (size_t i=0,j=n-1;i<n;j=i++)
		if ((p[i].y>y)!=(p[j].y>y) && x<(p[j].x-p[i].x)*(y-p[i].y)/(p[j].y-p[i].y)+p[i].x) yes=!yes;
	return yes;
}

static bool accepts_input(struct wlr_scene_buffer *buffer,double *sx,double *sy) {
	const struct window_chrome *c=buffer->node.data;
	return c && painted(c,buffer->node.x+*sx,buffer->node.y+*sy);
}

static void crop(struct window_chrome *c) {
	for (int i=0;i<BUFFERS;i++) {
		struct chrome_strip *s=&c->strips[i];
		struct wlr_box visible=s->box;
		bool show=s->pixels_w>0 && (!c->clipped || wlr_box_intersection(&visible,&s->box,&c->aperture));
		wlr_scene_node_set_enabled(&s->scene->node,show);
		if (!show) continue;
		double sx=(double)s->pixels_w/s->box.width,sy=(double)s->pixels_h/s->box.height;
		struct wlr_fbox src={(visible.x-s->box.x)*sx,(visible.y-s->box.y)*sy,visible.width*sx,visible.height*sy};
		wlr_scene_node_set_position(&s->scene->node,visible.x,visible.y);
		wlr_scene_buffer_set_dest_size(s->scene,visible.width,visible.height);
		wlr_scene_buffer_set_source_box(s->scene,c->clipped?&src:NULL);
	}
}

struct window_chrome *window_chrome_create(struct wlr_scene_tree *parent) {
	struct window_chrome *c=calloc(1,sizeof(*c));
	if (!c) return NULL;
	c->media.pointer=-1;
	c->tree=wlr_scene_tree_create(parent);
	if (!c->tree) { free(c);return NULL; }
	wlr_scene_node_set_enabled(&c->tree->node,false);
	for (int i=0;i<BUFFERS;i++) {
		struct wlr_scene_buffer *s=wlr_scene_buffer_create(c->tree,NULL);
		if (!s) { window_chrome_destroy(c);return NULL; }
		c->strips[i].scene=s;
		s->node.data=c;
		s->point_accepts_input=accepts_input;
	}
	return c;
}

void window_chrome_destroy(struct window_chrome *c) {
	if (!c) return;
	wlr_scene_node_destroy(&c->tree->node);
	free(c->title);
	free(c->hints);
	free(c->media.title);
	free(c->media.artist);
	if(c->media.art) cairo_surface_destroy(c->media.art);
	free(c);
}

// Repaint the deck buffer alone; the footer metal and collar stay retained.
static void paint_deck(struct window_chrome *c) {
	struct chrome_strip *s=&c->strips[DECK];
	const struct wlr_box b=deck_box(c);
	if(!b.width || b.width<40 || !c->scale) {
		s->pixels_w=s->pixels_h=0;
		crop(c);
		return;
	}
	int w=(int)ceil(b.width*c->scale),h=(int)ceil(b.height*c->scale);
	cairo_surface_t *img=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,w,h);
	cairo_t *cr=cairo_create(img);
	cairo_scale(cr,(double)w/b.width,(double)h/b.height);
	draw_deck(cr,c,b.width);
	struct chrome_pixels *pixels=finish_pixels(cr,img,w,h);
	if(!pixels) return;
	s->box=b;
	s->pixels_w=w;s->pixels_h=h;
	wlr_scene_buffer_set_buffer(s->scene,&pixels->buffer);
	wlr_buffer_drop(&pixels->buffer);
	crop(c);
}

static void replace_text(char **slot,const char *value) {
	if(!value) value="";
	if(*slot && strncmp(*slot,value,1024)==0) return;
	free(*slot);
	// The Panel sends valid text, but the deck redraws it every frame; never hand
	// Pango a byte cut through a character.
	char *cut=strndup(value,1024);
	*slot=cut?g_utf8_make_valid(cut,-1):NULL;
	free(cut);
}

void window_chrome_media(struct window_chrome *c,const struct window_media *m) {
	if(!c || !m) return;
	struct chrome_media *d=&c->media;
	const bool shown=m->shown;
	if(d->shown!=shown) {
		d->shown=shown;
		// The footer height changes: repaint every strip at the next update.
		c->theme_generation=0;
		if(!shown) {
			d->level_count=0;
			d->pointer=-1;d->dragging=false;d->volume_until=d->flash_until=0;
			c->strips[DECK].pixels_w=c->strips[DECK].pixels_h=0;
			crop(c);
		}
	}
	d->playing=m->playing;d->caps=m->caps;
	d->position=m->position_ms;d->length=m->length_ms;d->sampled=m->sampled_ms;
	if(!m->playing) d->level_count=0;
	replace_text(&d->title,m->title);
	replace_text(&d->artist,m->artist);
	if(shown && c->theme_generation) paint_deck(c);
}

// The artwork's main colour: the mean of its vivid, mid-bright pixels,
// weighted by saturation. Dull or grey artwork gives no tint.
static bool art_tint(const unsigned char *pixels,int width,int height,unsigned *out) {
	double r=0,g=0,b=0,weight=0;
	for(int i=0;i<width*height;i++) {
		const unsigned char *p=pixels+(size_t)i*4;
		const double a=p[3]/255.;
		if(a<.5) continue;
		// Premultiplied BGRA in memory on little-endian ARGB32.
		const double pb=p[0]/255./a,pg=p[1]/255./a,pr=p[2]/255./a;
		const double hi=fmax(pr,fmax(pg,pb)),lo=fmin(pr,fmin(pg,pb));
		if(hi<.15 || lo>.92) continue;
		const double sat=(hi-lo)/hi,w=sat*sat;
		r+=pr*w;g+=pg*w;b+=pb*w;weight+=w;
	}
	if(weight<width*height*.02) return false;
	r/=weight;g/=weight;b/=weight;
	// Lift dark results so the tint reads on the dark glass.
	const double hi=fmax(r,fmax(g,b));
	if(hi<.55) {const double k=.55/hi;r*=k;g*=k;b*=k;}
	*out=((unsigned)lround(fmin(r,1)*255)<<16)|((unsigned)lround(fmin(g,1)*255)<<8)|(unsigned)lround(fmin(b,1)*255);
	return true;
}

void window_chrome_media_art(struct window_chrome *c,const unsigned char *pixels,int width,int height) {
	if(!c) return;
	if(c->media.art) cairo_surface_destroy(c->media.art);
	c->media.art=NULL;
	if(pixels && width>0 && height>0 && width<=128 && height<=128) {
		cairo_surface_t *art=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,width,height);
		if(cairo_surface_status(art)==CAIRO_STATUS_SUCCESS) {
			cairo_surface_flush(art);
			unsigned char *row=cairo_image_surface_get_data(art);
			const int stride=cairo_image_surface_get_stride(art);
			for(int y=0;y<height;y++) memcpy(row+y*stride,pixels+(size_t)y*width*4,(size_t)width*4);
			cairo_surface_mark_dirty(art);
			c->media.art=art;
		} else cairo_surface_destroy(art);
	}
	c->media.tinted=c->media.art && art_tint(pixels,width,height,&c->media.tint);
	if(c->media.shown && c->theme_generation) paint_deck(c);
}

void window_chrome_media_levels(struct window_chrome *c,const unsigned char *levels,int count) {
	if(!c || !c->media.shown) return;
	if(count<0) count=0;
	const double bass=count>WINDOW_MEDIA_BANDS?levels[WINDOW_MEDIA_BANDS]/255.:0;
	const double kick=count>WINDOW_MEDIA_BANDS+1?levels[WINDOW_MEDIA_BANDS+1]/255.:0;
	if(count>WINDOW_MEDIA_BANDS) count=WINDOW_MEDIA_BANDS;
	if(count==c->media.level_count && bass==c->media.bass && kick==c->media.kick &&
			(!count || memcmp(c->media.levels,levels,(size_t)count)==0)) return;
	if(count) memcpy(c->media.levels,levels,(size_t)count);
	c->media.level_count=count;
	c->media.bass=count?bass:0;c->media.kick=count?kick:0;
	if(c->theme_generation) paint_deck(c);
}

void window_chrome_media_pointer(struct window_chrome *c,double fraction,bool dragging) {
	if(!c || !c->media.shown) return;
	if(fraction<0) {fraction=-1;dragging=false;}
	else if(fraction>1) fraction=1;
	if(fraction==c->media.pointer && dragging==c->media.dragging) return;
	c->media.pointer=fraction;c->media.dragging=dragging;
	if(c->theme_generation) paint_deck(c);
}

void window_chrome_media_volume(struct window_chrome *c,unsigned percent,bool muted,long long until_ms) {
	if(!c || !c->media.shown) return;
	c->media.volume=percent;c->media.muted=muted;c->media.volume_until=until_ms;
	if(c->theme_generation) paint_deck(c);
}

void window_chrome_media_flash(struct window_chrome *c,int key,long long until_ms) {
	if(!c || !c->media.shown) return;
	c->media.flash=key;c->media.flash_until=until_ms;
	if(c->theme_generation) paint_deck(c);
}

bool window_chrome_media_contains(const struct window_chrome *c,double x,double y) {
	const struct wlr_box b=c?deck_box(c):(struct wlr_box){0};
	return b.width && x>=b.x && y>=b.y && x<b.x+b.width && y<b.y+b.height;
}

void window_chrome_media_refresh(struct window_chrome *c) {
	if(c && c->media.shown && c->theme_generation) paint_deck(c);
}

void window_chrome_media_tick(struct window_chrome *c) {
	if(c && c->media.shown && c->media.playing && c->theme_generation) paint_deck(c);
}

double window_chrome_media_seek(const struct window_chrome *c,double x) {
	const struct wlr_box b=c?deck_box(c):(struct wlr_box){0};
	if(!b.width) return -1;
	const struct deck_layout l=deck_layout(&c->media,b.width);
	if(!l.seekable || l.seek_r<=l.seek_l) return -1;
	const double t=(x-b.x-l.seek_l)/(l.seek_r-l.seek_l);
	return t<0?0:t>1?1:t;
}

void window_chrome_transmit(struct window_chrome *c,bool on) {
	if(!c || c->transmit==on) return;
	c->transmit=on;
	// Forget the painted generation so the next update repaints every strip.
	c->theme_generation=0;
}

void window_chrome_show(struct window_chrome *c,bool shown) {
	if (c) wlr_scene_node_set_enabled(&c->tree->node,shown);
}

void window_chrome_clip(struct window_chrome *c,const struct wlr_box *clip) {
	if (!c || (!clip&&!c->clipped) ||
		(clip&&c->clipped&&memcmp(&c->aperture,clip,sizeof(*clip))==0)) return;
	c->clipped=clip!=NULL;
	if (clip) c->aperture=*clip;
	crop(c);
}

void window_chrome_update(struct window_chrome *c,int w,int h,double scale,
		const char *name,bool focused,bool pinned,bool float_action,bool floating,bool maximized,bool small_actions,bool minimize,
		bool resizable,bool header,const char *hints) {
	const int top=(header?WINDOW_CHROME_TOP:WINDOW_CHROME_EDGE)+WINDOW_CONTENT_PAD;
	if (!c || w<2*CUT+26 || h<top+chrome_bottom(c)+WINDOW_CONTENT_PAD+1 || w>16384 || h>16384) return;
	scale=isfinite(scale)?fmax(1,fmin(4,scale)):1;
	if (!name) name="";
	if (!hints) hints="";
	const bool same_hints=c->hints&&strncmp(c->hints,hints,1024)==0;
	const bool same_theme=c->theme_generation==shell_generation;
	if (same_theme&&c->w==w&&c->h==h&&c->scale==scale&&c->focused==focused&&c->pinned==pinned&&
			c->float_action==float_action&&c->floating==floating&&c->maximized==maximized&&
			c->small_actions==small_actions&&c->minimize==minimize&&c->resizable==resizable&&
			c->header==header&&c->title&&strncmp(c->title,name,4096)==0&&
			same_hints) return;
	struct window_chrome next=*c;
	next.theme_generation=shell_generation;
	next.w=w;next.h=h;next.scale=scale;next.title=strndup(name,4096);next.hints=strndup(hints,1024);
	next.focused=focused;next.float_action=float_action;next.floating=floating;next.maximized=maximized;
	next.pinned=pinned;next.header=header;
	next.small_actions=small_actions;next.minimize=minimize;next.resizable=resizable;
	if (!next.title || !next.hints) {
		free(next.title);
		free(next.hints);
		return;
	}
	const int bottom=chrome_bottom(c)+WINDOW_CONTENT_PAD,edge=WINDOW_CONTENT_EDGE;
	struct wlr_box boxes[STRIPS]={{0,0,w,top},{0,h-bottom,w,bottom},
		{0,top,edge,h-top-bottom},{w-edge,top,edge,h-top-bottom}};
	// Focus changes the outline on every strip. Title and controls affect
	// the header; hints and the resize corner affect the footer.
	int dirty=same_theme&&c->w==w&&c->h==h&&c->scale==scale&&c->focused==focused&&
		c->header==header&&group_member(c)==group_member(&next)?
		(same_hints&&c->resizable==resizable?1:2):STRIPS;
	struct chrome_pixels *pixels[STRIPS]={0};
	for (int i=0;i<dirty;i++) {
		pixels[i]=draw_strip(&next,boxes[i],i);
		if (pixels[i]) continue;
		for (int j=0;j<i;j++) wlr_buffer_drop(&pixels[j]->buffer);
		free(next.title);
		free(next.hints);
		return;
	}
	free(c->title);
	free(c->hints);
	*c=next;
	for (int i=0;i<dirty;i++) {
		struct chrome_strip *s=&c->strips[i];
		s->box=boxes[i];
		s->pixels_w=pixels[i]->buffer.width;
		s->pixels_h=pixels[i]->buffer.height;
		wlr_scene_buffer_set_buffer(s->scene,&pixels[i]->buffer);
		wlr_buffer_drop(&pixels[i]->buffer);
	}
	if(dirty>1) paint_deck(c);
	else crop(c);
}

bool window_chrome_owns_node(const struct window_chrome *c,const struct wlr_scene_node *node) {
	return c && node && node->parent==c->tree;
}

enum window_chrome_hit window_chrome_hit_at(const struct window_chrome *c,double x,double y) {
	if (!c||!c->tree->node.enabled||x<0||y<0||x>=c->w||y>=c->h||
			(c->clipped&&!inside(c->aperture,x,y))) return WINDOW_CHROME_NONE;
	for (int i=0;i<4;i++)
		if (inside(control(c,i),x,y)) return (enum window_chrome_hit)(WINDOW_CHROME_FLOAT+i);
	const struct wlr_box deck=deck_box(c);
	if(inside(deck,x,y) && c->strips[DECK].pixels_w) {
		const struct deck_layout l=deck_layout(&c->media,deck.width);
		const double dx=x-deck.x,dy=y-deck.y;
		const struct { struct wlr_box box; enum window_chrome_hit hit; unsigned cap; } keys[]={
			{l.previous,WINDOW_CHROME_MEDIA_PREVIOUS,WINDOW_MEDIA_CAN_PREVIOUS},
			{l.toggle,WINDOW_CHROME_MEDIA_TOGGLE,WINDOW_MEDIA_CAN_TOGGLE},
			{l.next,WINDOW_CHROME_MEDIA_NEXT,WINDOW_MEDIA_CAN_NEXT},
		};
		for(size_t i=0;i<3;i++)
			if(inside(keys[i].box,dx,dy)) return c->media.caps&keys[i].cap?keys[i].hit:WINDOW_CHROME_FRAME;
		if(l.seekable && dy>=DECK_H-DECK_SEEK_BAND && dx>=l.seek_l-3 && dx<=l.seek_r+3)
			return WINDOW_CHROME_MEDIA_SEEK;
		return WINDOW_CHROME_FRAME;
	}
	if (c->resizable&&x>=c->w-2*WINDOW_CHROME_EDGE&&y>=c->h-2*WINDOW_CHROME_EDGE) return WINDOW_CHROME_RESIZE;
	if (!painted(c,x,y)) return WINDOW_CHROME_NONE;
	if (y<chrome_top(c)) return c->header?WINDOW_CHROME_TITLE:WINDOW_CHROME_FRAME;
	if (y<chrome_top(c)+WINDOW_CONTENT_PAD || y>=c->h-chrome_bottom(c)-WINDOW_CONTENT_PAD ||
			x<WINDOW_CONTENT_EDGE || x>=c->w-WINDOW_CONTENT_EDGE) return WINDOW_CHROME_FRAME;
	return WINDOW_CHROME_NONE;
}

struct wlr_box window_chrome_maximize_box(const struct window_chrome *c) {
	return c?control(c,1):(struct wlr_box){0};
}

enum {
	RESIZE_MARK=28, RESIZE_MARK_PIXELS=RESIZE_MARK*2,
	RESIZE_STRIPE_PERIOD=12, RESIZE_TILE=240,
	RESIZE_TILE_PIXELS=(RESIZE_TILE+RESIZE_STRIPE_PERIOD)*2,
};

struct window_resize_preview {
	struct wlr_scene_tree *tree, *stripes;
	struct wlr_scene_buffer *marks[4];
	struct wlr_buffer *tile;
};

static struct wlr_buffer *resize_stripe_tile(void) {
	cairo_surface_t *img=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,
		RESIZE_TILE_PIXELS,RESIZE_TILE_PIXELS);
	cairo_t *cr=cairo_create(img);
	const int extent=RESIZE_TILE_PIXELS/2;
	cairo_scale(cr,2,2);
	shell_ink(cr,shell.well,.22);
	cairo_paint(cr);
	shell_ink(cr,shell.focus,.26);
	cairo_set_line_width(cr,1.5);
	for (int p=0;p<=2*extent;p+=RESIZE_STRIPE_PERIOD) {
		cairo_move_to(cr,p,0);
		cairo_line_to(cr,p-extent,extent);
	}
	cairo_stroke(cr);
	struct chrome_pixels *pixels=finish_pixels(cr,img,RESIZE_TILE_PIXELS,RESIZE_TILE_PIXELS);
	return pixels ? &pixels->buffer : NULL;
}

void window_resize_preview_destroy(struct window_resize_preview *preview) {
	if (!preview) return;
	if (preview->tree) wlr_scene_node_destroy(&preview->tree->node);
	if (preview->tile) wlr_buffer_drop(preview->tile);
	free(preview);
}

struct window_resize_preview *window_resize_preview_create(struct wlr_scene_tree *parent) {
	struct window_resize_preview *preview=calloc(1,sizeof(*preview));
	if (!preview) return NULL;
	preview->tree=wlr_scene_tree_create(parent);
	if (!preview->tree) goto failed;
	wlr_scene_node_set_enabled(&preview->tree->node,false);
	preview->stripes=wlr_scene_tree_create(preview->tree);
	preview->tile=resize_stripe_tile();
	if (!preview->stripes || !preview->tile) goto failed;
	for (int i=0;i<4;i++) {
		cairo_surface_t *img=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,
			RESIZE_MARK_PIXELS,RESIZE_MARK_PIXELS);
		cairo_t *cr=cairo_create(img);
		cairo_scale(cr,2,2);
		cairo_translate(cr,(i&1)?RESIZE_MARK:0,(i&2)?RESIZE_MARK:0);
		cairo_scale(cr,(i&1)?-1:1,(i&2)?-1:1);
		cairo_move_to(cr,1.25,RESIZE_MARK);
		cairo_line_to(cr,1.25,CUT+1.25);
		cairo_line_to(cr,CUT+1.25,1.25);
		cairo_line_to(cr,RESIZE_MARK,1.25);
		shell_ink(cr,shell.focus,.96);
		cairo_set_line_width(cr,2);
		cairo_stroke(cr);
		struct chrome_pixels *pixels=finish_pixels(cr,img,RESIZE_MARK_PIXELS,RESIZE_MARK_PIXELS);
		if (!pixels) goto failed;
		struct wlr_scene_buffer *mark=wlr_scene_buffer_create(preview->tree,&pixels->buffer);
		wlr_buffer_drop(&pixels->buffer);
		if (!mark) goto failed;
		wlr_scene_buffer_set_dest_size(mark,RESIZE_MARK,RESIZE_MARK);
		preview->marks[i]=mark;
	}
	return preview;

failed:
	window_resize_preview_destroy(preview);
	return NULL;
}

void window_resize_preview_hide(struct window_resize_preview *preview) {
	wlr_scene_node_set_enabled(&preview->tree->node,false);
}

static void place_resize_stripes(struct window_resize_preview *preview,const cairo_region_t *region) {
	struct wl_list *children=&preview->stripes->children;
	struct wl_list *unused=children->next;
	for (int i=0;i<cairo_region_num_rectangles(region);i++) {
		cairo_rectangle_int_t band;
		cairo_region_get_rectangle(region,i,&band);
		int right=band.x+band.width,bottom=band.y+band.height;
		for (int y=band.y;y<bottom;y+=RESIZE_TILE) {
			for (int x=band.x;x<right;x+=RESIZE_TILE) {
				struct wlr_scene_buffer *tile;
				if (unused==children) {
					tile=wlr_scene_buffer_create(preview->stripes,preview->tile);
					if (!tile) return;
				} else {
					struct wlr_scene_node *node=wl_container_of(unused,node,link);
					unused=unused->next;
					tile=wlr_scene_buffer_from_node(node);
				}
				int width=right-x<RESIZE_TILE ? right-x : RESIZE_TILE;
				int height=bottom-y<RESIZE_TILE ? bottom-y : RESIZE_TILE;
				// Anchor the pattern in output coordinates so it is continuous
				// across bands and does not swim as their edges move.
				struct wlr_fbox source={2*(x%RESIZE_STRIPE_PERIOD),2*(y%RESIZE_STRIPE_PERIOD),
					2*width,2*height};
				wlr_scene_buffer_set_source_box(tile,&source);
				wlr_scene_buffer_set_dest_size(tile,width,height);
				wlr_scene_node_set_position(&tile->node,x,y);
				wlr_scene_node_set_enabled(&tile->node,true);
			}
		}
	}
	for (;unused!=children;unused=unused->next) {
		struct wlr_scene_node *node=wl_container_of(unused,node,link);
		wlr_scene_node_set_enabled(node,false);
	}
}

void window_resize_preview_place(struct window_resize_preview *preview,
		const struct wlr_box *original,const struct wlr_box *proposed,int width,int height) {
	cairo_rectangle_int_t before={original->x,original->y,original->width,original->height};
	cairo_rectangle_int_t after={proposed->x,proposed->y,proposed->width,proposed->height};
	cairo_rectangle_int_t output={0,0,width,height};
	cairo_region_t *changed=cairo_region_create_rectangle(&before);
	cairo_region_xor_rectangle(changed,&after);
	cairo_region_intersect_rectangle(changed,&output);
	place_resize_stripes(preview,changed);
	cairo_region_destroy(changed);
	for (int i=0;i<4;i++) {
		wlr_scene_node_set_position(&preview->marks[i]->node,
			proposed->x+((i&1)?proposed->width-RESIZE_MARK:0),
			proposed->y+((i&2)?proposed->height-RESIZE_MARK:0));
		wlr_scene_node_set_enabled(&preview->marks[i]->node,true);
	}
	wlr_scene_node_set_enabled(&preview->tree->node,true);
}

void window_resize_preview_band(struct window_resize_preview *preview,struct wlr_box band,
		int width,int height) {
	struct wlr_box visible;
	if(!wlr_box_intersection(&visible,&band,&(struct wlr_box){0,0,width,height})) {
		window_resize_preview_hide(preview);
		return;
	}
	cairo_rectangle_int_t rect={visible.x,visible.y,visible.width,visible.height};
	cairo_region_t *region=cairo_region_create_rectangle(&rect);
	place_resize_stripes(preview,region);
	cairo_region_destroy(region);
	for(int i=0;i<4;i++) wlr_scene_node_set_enabled(&preview->marks[i]->node,false);
	wlr_scene_node_set_enabled(&preview->tree->node,true);
}

bool window_chrome_pip(struct wlr_scene_buffer *target,int width,int height,double scale,
		const char *title,bool movable,bool left,bool has_origin) {
	int pw=ceil(width*scale),ph=ceil(height*scale);
	cairo_surface_t *image=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,pw,ph);
	cairo_t *cr=cairo_create(image);
	cairo_scale(cr,(double)pw/width,(double)ph/height);
	const double cut=6,in=.65,w=width-in,h=height-in;
	const struct point contour[]={{cut,in},{w-cut,in},{w,cut},{w,h-cut},
		{w-cut,h},{cut,h},{in,h-cut},{in,cut}};
	path(cr,contour,8);
	shell_ink(cr,shell.glass,1);
	cairo_fill(cr);
	shell_ink(cr,shell.member_edge,1);
	cairo_set_line_width(cr,1.15);
	for(int i=0;i<4;i++) {
		cairo_save(cr);
		cairo_translate(cr,i&1?width:0,i&2?height:0);
		cairo_scale(cr,i&1?-1:1,i&2?-1:1);
		const double diag=cut+in*(sqrt(2.)-1.);
		cairo_move_to(cr,in,14);cairo_line_to(cr,in,diag);
		cairo_line_to(cr,diag,in);cairo_line_to(cr,16,in);
		cairo_stroke(cr);
		cairo_restore(cr);
	}
	shell_ink(cr,shell.edge,1);
	cairo_set_line_width(cr,1);
	cairo_move_to(cr,2,PIP_HEADER-.5);cairo_line_to(cr,width-2,PIP_HEADER-.5);cairo_stroke(cr);
	shell_ink(cr,shell.text,1);
	const double y=PIP_HEADER*.5,x=width-PIP_CONTROL*.5;
	cairo_move_to(cr,x-3,y-3);cairo_line_to(cr,x+3,y+3);
	cairo_move_to(cr,x+3,y-3);cairo_line_to(cr,x-3,y+3);
	cairo_stroke(cr);
	if(has_origin) {
		double o=x-PIP_CONTROL;
		cairo_move_to(cr,o+3,y+4);cairo_line_to(cr,o-4,y+4);
		cairo_line_to(cr,o-4,y-4);cairo_line_to(cr,o+3,y-4);cairo_line_to(cr,o+3,y-1);
		cairo_move_to(cr,o+5,y-3);cairo_line_to(cr,o-1,y+3);
		cairo_line_to(cr,o-1,y-1);
		cairo_move_to(cr,o-1,y+3);cairo_line_to(cr,o+3,y+3);
		cairo_stroke(cr);
	}
	cairo_rectangle(cr,9,y-4,13,8);cairo_stroke(cr);
	cairo_rectangle(cr,16,y,4,3);cairo_fill(cr);
	if(movable) {
		cairo_save(cr);
		cairo_translate(cr,left?width-8:8,height-2);
		cairo_scale(cr,left?1:-1,1);
		cairo_move_to(cr,-4,0);cairo_line_to(cr,2,-6);
		cairo_move_to(cr,0,0);cairo_line_to(cr,3,-3);
		cairo_stroke(cr);
		cairo_restore(cr);
	}
	int text_width=width-28-PIP_CONTROL*(has_origin?2:1);
	if(text_width>0) {
		PangoLayout *layout=pango_cairo_create_layout(cr);
		PangoFontDescription *font=pango_font_description_new();
		pango_font_description_set_family(font,shell_ui_font);
		pango_font_description_set_weight(font,PANGO_WEIGHT_MEDIUM);
		pango_font_description_set_absolute_size(font,12*PANGO_SCALE);
		pango_layout_set_font_description(layout,font);
		pango_layout_set_single_paragraph_mode(layout,TRUE);
		pango_layout_set_ellipsize(layout,PANGO_ELLIPSIZE_END);
		pango_layout_set_width(layout,text_width*PANGO_SCALE);
		pango_layout_set_text(layout,title,-1);
		int th;
		pango_layout_get_pixel_size(layout,NULL,&th);
		cairo_move_to(cr,28,y-th*.5);
		pango_cairo_show_layout(cr,layout);
		pango_font_description_free(font);
		g_object_unref(layout);
	}
	struct chrome_pixels *pixels=finish_pixels(cr,image,pw,ph);
	if(!pixels) return false;
	wlr_scene_buffer_set_buffer(target,&pixels->buffer);
	wlr_buffer_drop(&pixels->buffer);
	wlr_scene_buffer_set_dest_size(target,width,height);
	return true;
}
