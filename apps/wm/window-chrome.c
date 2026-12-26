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

// Four strips of metal, the media deck, the key tab, then the dark fillets
// behind the app's corners.
enum { TOP, BOTTOM, LEFT, RIGHT, DECK, KEYS, WELL, BUFFERS=WELL+4 };
enum { CUT=10, LIGHT_BAR=3, CORNER_WELL=16, CHIN_PAD=14, NAME_ICON=16, NAME_GAP=7,
	CONTROL_W=26, CONTROL_MIN=18, PIN_MARK_W=22, MIC_MARK_W=17, CAMERA_MARK_W=23, TX_MARK_W=36, GROUP_PLATE_W=100 };
// Lower-edge type: the name, title and note, then the small labels.
enum { CHIN_TEXT=13, CHIN_LABEL=11 };
// An engraved load scale: its label, then ten slanted ticks. The lamp marks a note.
enum { SCALE_LABEL=29, SCALE_TICKS=10, SCALE_PITCH=5, SCALE_W=SCALE_LABEL+SCALE_TICKS*SCALE_PITCH+2,
	SCALE_GAP=12, SCALE_H=10, NOTE_LAMP=22,
	// What quiet scales leave for the name and title, and the frame they need
	// beside a deck.
	QUIET_NAME=200, QUIET_DECK=960,
	// The switch left of the scales, as tall as a tab: two segments in one slot.
	SWITCH_W=54, SWITCH_PAD=2, SWITCH_GAP=9, SWITCH_CUT=4 };
// Same-app tabs: engraved plates after the name, all TAB_FIXED wide, or an equal
// share of a shorter edge. Under TAB_LEAST a plate keeps only its number. A
// plate with a title ends in its own Close.
enum { TAB_H=19, TAB_CUT=5, TAB_PAD=10, TAB_GAP=5, TAB_LAMP=16, TAB_FIGURE=14, TAB_LEAST=76, TAB_FIXED=160,
	TAB_CLOSE=22, TAB_NUMBER=24, TAB_SLIM=17, TAB_COUNT=44, TAB_NAME=110 };
// The key tab that rises from the lower edge while Meta is held.
enum { KEYS_H=28, KEYS_CUT=12, KEYS_PAD=22 };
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
	double sunk;
	bool leaving;
	// The width a sliding deck will rest at, which decides what it holds.
	int rest;
};

struct window_chrome {
	// The metal over the frame's edges, and the fillets below the app.
	struct wlr_scene_tree *tree,*under;
	// The frame strips, then the deck and key tab, which repaint on their own.
	struct chrome_strip strips[BUFFERS];
	struct chrome_media media;
	int w,h;
	double scale;
	unsigned theme_generation;
	int bottom; // the drawn lower edge
	bool clipped,transmit,stale;
	struct window_frame look;
	char *name,*title,*note;
	struct chrome_tab {char *title;bool attention;} tabs[WINDOW_TABS];
	int name_width,note_width;
	cairo_surface_t *icon;
	uint64_t icon_serial;
	struct { char *hints; int w,width,risen; double scale; unsigned generation; } keys;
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

static PangoFontMap *font_map;

bool window_chrome_add_font(const char *path) {
	if(!font_map) font_map=pango_cairo_font_map_new();
	return pango_font_map_add_font_file(font_map,path,NULL);
}

void window_chrome_clear_fonts(void) {g_clear_object(&font_map);}

// One line of interface text in the shell's bundled face.
static PangoLayout *text_layout(cairo_t *cr,double size,bool semibold) {
	PangoLayout *layout;
	if(font_map) {
		PangoContext *context=pango_font_map_create_context(font_map);
		pango_cairo_update_context(cr,context);
		layout=pango_layout_new(context);
		g_object_unref(context);
	} else layout=pango_cairo_create_layout(cr);
	PangoFontDescription *font=pango_font_description_new();
	pango_font_description_set_family(font,shell_ui_font);
	pango_font_description_set_weight(font,semibold?PANGO_WEIGHT_SEMIBOLD:PANGO_WEIGHT_NORMAL);
	pango_font_description_set_absolute_size(font,size*PANGO_SCALE);
	pango_layout_set_font_description(layout,font);
	pango_layout_set_single_paragraph_mode(layout,TRUE);
	pango_font_description_free(font);
	return layout;
}

int window_media_rise(double sunk) {
	return (int)lround(WINDOW_MEDIA_DECK*(1-sunk));
}

// The lower edge gains the deck row while a player is shown.
static int chrome_bottom(const struct window_chrome *c) {
	return WINDOW_CHROME_BOTTOM+(c->media.shown?window_media_rise(c->media.sunk):0);
}

// A slide blends the edge's two resting layouts: plain, and with the deck. Both
// keep their parts apart, so every step between them does too.
static bool deck_slides(const struct window_chrome *c) {return c->media.shown && c->media.sunk>0;}
static struct window_chrome deck_rest(const struct window_chrome *c,bool deck) {
	struct window_chrome rest=*c;
	rest.media.shown=deck;
	rest.media.sunk=0;
	return rest;
}
static double unit(double v) {return fmax(0,fmin(1,v));}
static int blend(int plain,int deck,double sunk) {return (int)lround(deck+(plain-deck)*sunk);}
static struct wlr_box blend_box(struct wlr_box plain,struct wlr_box deck,double sunk) {
	return (struct wlr_box){blend(plain.x,deck.x,sunk),blend(plain.y,deck.y,sunk),
		blend(plain.width,deck.width,sunk),blend(plain.height,deck.height,sunk)};
}
// What only one layout has is gone before the other's parts take its place.
static double plain_ink(double sunk) {return unit(3*sunk-2);}
static double deck_ink(double sunk) {return unit(1-sunk/.75);}

// The metal this frame belongs to, in frame coordinates: its own bounds, or
// the shared hull of its group.
static struct wlr_box hull(const struct window_chrome *c) {
	const struct window_frame *f=&c->look;
	if(f->hull_w<=0 || f->hull_h<=0) return (struct wlr_box){0,0,c->w,c->h};
	return (struct wlr_box){f->hull_x,f->hull_y,f->hull_w,f->hull_h};
}

static bool hull_left(const struct window_chrome *c) {return hull(c).x>=0;}
static bool hull_right(const struct window_chrome *c) {
	const struct wlr_box b=hull(c);
	return b.x+b.width<=c->w;
}
static bool hull_bottom(const struct window_chrome *c) {
	const struct wlr_box b=hull(c);
	return b.y+b.height<=c->h;
}

static struct wlr_box group_plate(const struct window_chrome *c) {
	if(!c->look.group) return (struct wlr_box){0};
	const int right=c->w-(hull_right(c)?CHIN_PAD:WINDOW_CHROME_EDGE+2);
	const int h=chrome_bottom(c);
	return (struct wlr_box){right-GROUP_PLATE_W,c->h-h,GROUP_PLATE_W,h};
}

static struct wlr_box group_minimize(const struct window_chrome *c) {
	const struct wlr_box p=group_plate(c);
	return p.width?(struct wlr_box){p.x+p.width-CONTROL_W,p.y,CONTROL_W,p.height}:p;
}

static int chin_left(const struct window_chrome *c) {
	return hull_left(c)?CHIN_PAD:WINDOW_CHROME_EDGE+4;
}

// Where the lower edge's own marks end: the resize corner, the group plate
// or the hull's cut.
static int chin_right(const struct window_chrome *c) {
	if(c->look.group) return group_plate(c).x-6;
	if(c->look.resizable) return c->w-WINDOW_CHROME_GRIP;
	return c->w-(hull_right(c)?CHIN_PAD-4:WINDOW_CHROME_EDGE);
}

// Actions run left to right as Float, Minimize, Maximize, Close. Each target
// is as tall as the lower edge.
static struct wlr_box control(const struct window_chrome *c,int which) {
	static const int order[4]={0,2,1,3};
	const struct window_frame *f=&c->look;
	// Stage has no Maximize; a group minimizes from its plate.
	const bool has[4]={f->float_action && !f->small_actions,!(f->small_actions && f->minimize),f->minimize,true};
	if(which<0 || which>3 || !has[which]) return (struct wlr_box){0};
	int count=0,position=0;
	for(int i=0;i<4;i++) {
		if(order[i]==which) position=count;
		count+=has[order[i]];
	}
	const int right=chin_right(c),room=(right-chin_left(c)-NAME_ICON-NAME_GAP)/count;
	if(room<CONTROL_MIN) return (struct wlr_box){0};
	const int size=room<CONTROL_W?room:CONTROL_W,h=chrome_bottom(c);
	return (struct wlr_box){right-(count-position)*size,c->h-h,size,h};
}

// Left end of the actions, or of whatever follows the name when none fit.
static int actions_left(const struct window_chrome *c) {
	int left=chin_right(c);
	for(int i=0;i<4;i++) {
		const struct wlr_box b=control(c,i);
		if(b.width && b.x<left) left=b.x;
	}
	return left;
}

// The line the name, marks and actions share, above the light bar.
static double chin_middle(const struct window_chrome *c) {
	return c->h-(chrome_bottom(c)+LIGHT_BAR)*.5;
}

static int marks_width(const struct window_chrome *c) {
	return (c->look.pinned?PIN_MARK_W:0)+(c->look.microphone?MIC_MARK_W:0)+
		(c->look.camera?CAMERA_MARK_W:0)+(c->transmit?TX_MARK_W:0);
}

// The load scales, left of the actions: side by side, or stacked beside a deck.
// The name and a note come first, so a narrow frame keeps only the higher
// scale, then none. The switch shows only with both, and quiet scales give way
// together with it.
struct scales {struct wlr_box cpu,ram,change;int left;double cpu_ink,ram_ink,change_ink;};
static void scales_switch(const struct window_chrome *c,struct scales *s) {
	s->change=(struct wlr_box){s->left-SWITCH_GAP-SWITCH_W,(int)(chin_middle(c)-TAB_H*.5),SWITCH_W,TAB_H};
	s->left=s->change.x;
}
static struct wlr_box scale_slide(struct wlr_box plain,struct wlr_box deck,double sunk,double *ink) {
	if(plain.width && deck.width) return blend_box(plain,deck,sunk);
	*ink=plain.width?plain_ink(sunk):unit(1-2*sunk);
	return *ink>0?plain.width?plain:deck:(struct wlr_box){0};
}
static struct scales scales_layout(const struct window_chrome *c) {
	const struct window_frame *f=&c->look;
	const int right=actions_left(c);
	struct scales s={.left=right,.cpu_ink=1,.ram_ink=1,.change_ink=1};
	if(deck_slides(c)) {
		const struct window_chrome a=deck_rest(c,false),b=deck_rest(c,true);
		const struct scales plain=scales_layout(&a),deck=scales_layout(&b);
		const double sunk=c->media.sunk;
		s.cpu=scale_slide(plain.cpu,deck.cpu,sunk,&s.cpu_ink);
		s.ram=scale_slide(plain.ram,deck.ram,sunk,&s.ram_ink);
		s.change=scale_slide(plain.change,deck.change,sunk,&s.change_ink);
		s.left=blend(plain.left,deck.left,sunk);
		return s;
	}
	bool cpu=f->cpu_high,ram=f->ram_high;
	const int y=(int)(chin_middle(c)-SCALE_H*.5),x=right-10-SCALE_W;
	const int change=f->load_switch?SWITCH_W+SWITCH_GAP:0;
	if(c->media.shown) {
		// The deck is centred, so the switch takes its room twice.
		const bool roomy=c->w>=QUIET_DECK+2*change;
		if(f->load && roomy) cpu=ram=true;
		if((!cpu && !ram) || c->w<560) return s;
		const int rise=cpu && ram?9:0;
		if(cpu) s.cpu=(struct wlr_box){x,y-rise,SCALE_W,SCALE_H};
		if(ram) s.ram=(struct wlr_box){x,y+rise,SCALE_W,SCALE_H};
		s.left=x;
		if(cpu && ram && change && roomy) scales_switch(c,&s);
		return s;
	}
	const int pair=2*SCALE_W+SCALE_GAP,spare=right-10-chin_left(c)-NAME_ICON-NAME_GAP-marks_width(c);
	// Tabs reserve by their number, so a changing title never moves the scales.
	const int n=f->tab_count,room=spare-(n?n*(TAB_NUMBER+TAB_GAP)+TAB_LEAST:c->note?180:100);
	if(f->load && spare-(n?TAB_NAME+n*(TAB_FIXED+TAB_GAP):QUIET_NAME)>=pair+change) cpu=ram=true;
	if(cpu && ram && room<pair) {
		if(f->ram>f->cpu) cpu=false;
		else ram=false;
	}
	if((!cpu && !ram) || room<SCALE_W) return s;
	if(ram) {s.ram=(struct wlr_box){x,y,SCALE_W,SCALE_H};s.left=x;}
	if(cpu) {
		s.cpu=(struct wlr_box){ram?x-SCALE_GAP-SCALE_W:x,y,SCALE_W,SCALE_H};
		s.left=s.cpu.x;
	}
	if(cpu && ram && change && room>=pair+change) scales_switch(c,&s);
	return s;
}

// Where the plates sit. The plates shrink first, then the name goes, then closed
// tabs keep only their number, and last a single plate counts them.
struct tab_row {
	int name,note,end,count;
	bool numbers;
	double figure; // how far titles have given way to numbers
	struct wlr_box box[WINDOW_TABS];
};
static int deck_note_room(const struct window_chrome *c);
static struct tab_row tabs_layout(const struct window_chrome *c);
static struct tab_row tabs_slide(const struct window_chrome *c) {
	const struct window_chrome a=deck_rest(c,false),b=deck_rest(c,true);
	const struct tab_row plain=tabs_layout(&a);
	struct tab_row row=tabs_layout(&b);
	const double sunk=c->media.sunk;
	row.note=blend(plain.note,deck_note_room(&b),sunk);
	const int y=(int)(chin_middle(c)-TAB_H*.5);
	// A narrow edge that counts its tabs has no plates to blend.
	const bool same=plain.count==row.count;
	for(int i=0;i<row.count;i++) {
		if(same) row.box[i]=blend_box(plain.box[i],row.box[i],sunk);
		row.box[i].y=y;row.box[i].height=TAB_H;
	}
	if(!same) return row;
	row.figure=row.figure+(plain.figure-row.figure)*sunk;
	row.numbers=row.figure>=.5;
	row.name=blend(plain.name,row.name,sunk);
	row.end=blend(plain.end,row.end,sunk);
	return row;
}
static struct tab_row tabs_layout(const struct window_chrome *c) {
	if(deck_slides(c) && c->look.tab_count) return tabs_slide(c);
	const int n=c->look.tab_count,open=c->look.tab_open;
	const bool deck=c->media.shown;
	const int left=chin_left(c)+(deck && c->w<300?0:NAME_ICON+NAME_GAP);
	struct tab_row row={.end=left};
	if(!n) return row;
	int room=deck?(c->w>=960?300:c->w>=640?210:c->w>=420?150:c->w>=340?TAB_COUNT:0):
		scales_layout(c).left-10-marks_width(c)-left;
	if(c->note && !deck) {
		row.note=MIN(NOTE_LAMP+c->note_width,180);
		if(room-row.note-8<n*(TAB_NUMBER+TAB_GAP)+TAB_LEAST) row.note=NOTE_LAMP;
		room-=row.note+8;
	}
	int width[WINDOW_TABS]={0};
	const int name=MIN(c->name_width,TAB_NAME);
	bool fits=false;
	for(int numbers=deck;numbers<2 && !fits;numbers++) for(int named=1;named>=0 && !fits;named--) {
		const int space=room-(named?name+10:0)-(n-1)*TAB_GAP;
		int rest=space;
		if(numbers) {
			for(int i=0;i<n;i++) if(i!=open) rest-=width[i]=TAB_NUMBER+(c->tabs[i].attention?TAB_LAMP:0);
			width[open]=MIN(TAB_FIXED,rest);
			fits=rest>=TAB_LEAST;
		} else {
			fits=space>=n*TAB_LEAST;
			for(int i=0;i<n;i++) width[i]=MIN(TAB_FIXED,space/n);
		}
		if(fits) {row.name=named?name:0;row.numbers=numbers;row.figure=numbers;}
	}
	if(!fits) {
		const int each=MIN((room-(n-1)*3)/n,TAB_NUMBER);
		row.numbers=true;row.figure=1;
		if(each<TAB_SLIM) {
			if(room<TAB_COUNT) return row;
			row.count=1;
			row.box[0]=(struct wlr_box){left,(int)(chin_middle(c)-TAB_H*.5),TAB_COUNT,TAB_H};
			row.end=left+TAB_COUNT;
			return row;
		}
		for(int i=0;i<n;i++) width[i]=each;
	}
	int x=left+(row.name?row.name+10:0);
	const int gap=fits?TAB_GAP:3;
	row.count=n;
	for(int i=0;i<n;i++) {
		row.box[i]=(struct wlr_box){x,(int)(chin_middle(c)-TAB_H*.5),width[i],TAB_H};
		x+=width[i]+gap;
	}
	row.end=x-gap;
	return row;
}

// The deck takes the middle of the lower edge, so the name has a fixed share.
static int name_room(const struct window_chrome *c) {
	const int x=chin_left(c)+NAME_ICON+NAME_GAP;
	if(c->look.tab_count) return MAX(0,tabs_layout(c).end-x);
	if(deck_slides(c)) {
		const struct window_chrome a=deck_rest(c,false),b=deck_rest(c,true);
		return blend(name_room(&a),name_room(&b),c->media.sunk);
	}
	if(c->media.shown) return c->w>=640?130:c->w>=560?110:c->w>=420?64:0;
	return scales_layout(c).left-10-marks_width(c)-x;
}

// Beside a deck a note has its own share, or only its lamp.
static int deck_note_room(const struct window_chrome *c) {
	if(!c->media.shown || !c->note) return 0;
	return c->w>=960?175:c->w>=420?NOTE_LAMP:0;
}

static void contour(const struct window_chrome *c,struct shell_point p[8]) {
	const struct wlr_box b=hull(c);
	shell_octagon(p,b.x,b.y,b.width,b.height,CUT);
}

static void path(cairo_t *cr,const struct point *p,size_t n) {
	cairo_new_path(cr);
	cairo_move_to(cr,p[0].x,p[0].y);
	for (size_t i=1;i<n;i++) cairo_line_to(cr,p[i].x,p[i].y);
	cairo_close_path(cr);
}

// The display-frame metal: one solid sheet, lit from above, brighter while
// this window or its group has focus.
struct hull_ink {unsigned top,bottom,lip,line,text;};
static struct hull_ink hull_ink(bool lit,bool focused) {
	struct hull_ink i;
	if(shell.machined) {
		i.top=lit?shell_mix(shell.active_header,SHELL_WHITE,.4):shell_mix(shell.metal,SHELL_BLACK,.09);
		i.bottom=shell_mix(shell.metal,SHELL_BLACK,lit?.07:.2);
		i.lip=SHELL_WHITE;
		i.line=shell_mix(shell.edge,SHELL_BLACK,.14);
		i.text=focused?shell.metal_ink:shell_mix(shell.metal_ink,shell.metal,.3);
	} else {
		i.top=lit?shell_mix(shell.active_header,shell.focus,.07):shell.header;
		i.bottom=lit?shell_mix(shell.metal,shell.active_header,.5):shell_mix(shell.header,shell.well,.4);
		i.lip=shell_mix(shell.active_header,shell.text,.17);
		i.line=lit?shell_mix(shell.edge,shell.text,.25):shell_mix(shell.edge,shell.metal,.42);
		i.text=focused?shell.text:shell_mix(shell.text,shell.header,.4);
	}
	return i;
}

static unsigned focus_ink(void) {return shell.machined?shell.focus_metal:shell.focus;}

static void button(cairo_t *cr,struct wlr_box b,double middle,int which,unsigned rgb,bool active) {
	if (!b.width) return;
	cairo_save(cr);
	cairo_translate(cr,b.x+b.width*.5,middle);
	cairo_scale(cr,.95,.95);
	shell_ink(cr,active?focus_ink():rgb,1);
	cairo_set_line_width(cr,1.6);
	cairo_set_line_cap(cr,CAIRO_LINE_CAP_SQUARE);
	cairo_set_line_join(cr,CAIRO_LINE_JOIN_MITER);
	if (which==0 && !active) {
		cairo_move_to(cr,1,-6);cairo_line_to(cr,6,-6);cairo_line_to(cr,6,-1);
		cairo_move_to(cr,6,-6);cairo_line_to(cr,-2,2);
		cairo_move_to(cr,-2,-5.5);cairo_line_to(cr,-6,-5.5);cairo_line_to(cr,-6,6);
		cairo_line_to(cr,5.5,6);cairo_line_to(cr,5.5,2);
	} else if (which==0) {
		cairo_move_to(cr,5,-5);cairo_line_to(cr,-1,1);
		cairo_move_to(cr,-1,-3);cairo_line_to(cr,-1,1);cairo_line_to(cr,3,1);
		cairo_move_to(cr,-2,-6);cairo_line_to(cr,-6,-6);cairo_line_to(cr,-6,6);
		cairo_line_to(cr,6,6);cairo_line_to(cr,6,2);
	} else if (which==1 && active) {
		cairo_rectangle(cr,-6,-3,9,9);
		cairo_move_to(cr,-3,-3);cairo_line_to(cr,-3,-6);cairo_line_to(cr,6,-6);
		cairo_line_to(cr,6,3);cairo_line_to(cr,3,3);
	} else if (which==1) {
		cairo_rectangle(cr,-5,-5,10,10);
	} else if(which==2) {
		cairo_move_to(cr,-5,4);cairo_line_to(cr,5,4);
	} else {
		cairo_move_to(cr,-4.5,-4.5);cairo_line_to(cr,4.5,4.5);
		cairo_move_to(cr,-4.5,4.5);cairo_line_to(cr,4.5,-4.5);
	}
	cairo_stroke(cr);
	cairo_restore(cr);
}

// The reserve tone: Classic's warning amber; Atlas deepens it on light metal.
static unsigned transmit_ink(void) {return shell.machined?shell_mix(shell.danger,shell.warn,.45):shell.warn;}

// Notes and hot scales. Amber does not carry on light metal, so the machined
// finish uses its primary, as the pin mark does.
static unsigned warn_ink(void) {return shell.machined?shell.primary:shell.warn;}

// A lamp and TX after the name while the window is captured.
static void transmit_badge(cairo_t *cr,double x,double middle) {
	const double cx=x+5;
	const unsigned rgb=transmit_ink();
	cairo_pattern_t *glow=cairo_pattern_create_radial(cx,middle,0,cx,middle,7);
	shell_stop(glow,0,rgb,.75);shell_stop(glow,1,rgb,0);
	cairo_arc(cr,cx,middle,7,0,2*G_PI);cairo_set_source(cr,glow);cairo_fill(cr);cairo_pattern_destroy(glow);
	cairo_arc(cr,cx,middle,3.2,0,2*G_PI);shell_ink(cr,rgb,1);cairo_fill(cr);
	PangoLayout *layout=text_layout(cr,CHIN_LABEL,true);
	pango_layout_set_text(layout,"TX",-1);
	int th;pango_layout_get_pixel_size(layout,NULL,&th);
	shell_ink(cr,shell.machined?shell.primary:rgb,1);
	cairo_move_to(cr,x+12,middle-th*.5);
	pango_cairo_show_layout(cr,layout);
	g_object_unref(layout);
}

// Lit cuts at the window's upper corners while it is captured.
static void transmit_marks(cairo_t *cr,const struct window_chrome *c) {
	const double in=2.4,cut=CUT-1,arm=26,w=c->w;
	cairo_move_to(cr,in,in+arm);cairo_line_to(cr,in,in+cut);cairo_line_to(cr,in+cut,in);cairo_line_to(cr,in+arm,in);
	cairo_move_to(cr,w-in-arm,in);cairo_line_to(cr,w-in-cut,in);cairo_line_to(cr,w-in,in+cut);cairo_line_to(cr,w-in,in+arm);
	shell_ink(cr,transmit_ink(),1);cairo_set_line_width(cr,2.4);cairo_set_line_join(cr,CAIRO_LINE_JOIN_MITER);cairo_stroke(cr);
}

// One line of lower-edge text within width; returns the width it took.
static int chin_text(cairo_t *cr,const struct window_chrome *c,const char *text,double x,double middle,
		int width,bool semibold,unsigned rgb,double alpha) {
	PangoLayout *layout=text_layout(cr,CHIN_TEXT,semibold);
	pango_layout_set_width(layout,width*PANGO_SCALE);
	pango_layout_set_ellipsize(layout,PANGO_ELLIPSIZE_END);
	pango_layout_set_text(layout,text,-1);
	int used,height;
	pango_layout_get_pixel_size(layout,&used,&height);
	if(shell.machined && c->look.lit) {
		// Engraved lettering catches light on its lower edge.
		cairo_set_source_rgba(cr,1,1,1,.6*alpha);
		cairo_move_to(cr,x,middle-height*.5+1);
		pango_cairo_show_layout(cr,layout);
	}
	shell_ink(cr,rgb,alpha);
	cairo_move_to(cr,x,middle-height*.5);
	pango_cairo_show_layout(cr,layout);
	g_object_unref(layout);
	return used;
}

static int chin_text_width(cairo_t *cr,const char *text) {
	PangoLayout *layout=text_layout(cr,CHIN_TEXT,true);
	pango_layout_set_text(layout,text,-1);
	int width;
	pango_layout_get_pixel_size(layout,&width,NULL);
	g_object_unref(layout);
	return width;
}

static void slant(cairo_t *cr,double x,double y,double w,double h) {
	const double lean=h*.25;
	cairo_move_to(cr,x+lean,y);cairo_line_to(cr,x+lean+w,y);
	cairo_line_to(cr,x+w,y+h);cairo_line_to(cr,x,y+h);
	cairo_close_path(cr);
}

// Ten ticks cut into the metal; the lit ones show the app's share of the host.
// Only a high scale takes the focus or warning color.
static void draw_scale(cairo_t *cr,const struct window_chrome *c,struct wlr_box b,const char *label,
		int lit,bool high,bool hot,const struct hull_ink *ink) {
	if(!b.width) return;
	const double alpha=(c->look.focused?1:.75)*(high?1:.7);
	PangoLayout *layout=text_layout(cr,CHIN_LABEL,true);
	pango_layout_set_text(layout,label,-1);
	int height;
	pango_layout_get_pixel_size(layout,NULL,&height);
	shell_ink(cr,ink->text,high?.8:.6);
	cairo_move_to(cr,b.x,b.y+(b.height-height)*.5);
	pango_cairo_show_layout(cr,layout);
	g_object_unref(layout);
	const unsigned slot=shell_mix(ink->bottom,SHELL_BLACK,shell.machined?.25:.5);
	for(int i=0;i<SCALE_TICKS;i++) {
		const double x=b.x+SCALE_LABEL+i*SCALE_PITCH;
		if(i<lit) {
			slant(cr,x,b.y,2.6,b.height);
			shell_ink(cr,hot?warn_ink():high?focus_ink():ink->text,alpha);
			cairo_fill(cr);
			continue;
		}
		// The slot's lower right wall catches the light.
		slant(cr,x+.8,b.y+.8,2.6,b.height);shell_ink(cr,ink->lip,shell.machined?.7:.45);cairo_fill(cr);
		slant(cr,x,b.y,2.6,b.height);shell_ink(cr,slot,1);cairo_fill(cr);
	}
}

// A chamfered microphone and camera while the app records. They keep the
// warning tone on an unfocused frame.
static void microphone_mark(cairo_t *cr,double left,double center) {
	cairo_save(cr);
	cairo_translate(cr,left,center);
	cairo_scale(cr,1.15,1.15);
	const double x=0,middle=0;
	shell_ink(cr,warn_ink(),1);
	struct shell_point body[8];
	shell_octagon(body,x+2.5,middle-6,4,7,1.2);
	shell_contour(cr,body,8,0);
	cairo_fill(cr);
	cairo_set_line_width(cr,1.2);
	cairo_move_to(cr,x+.6,middle-1.5);cairo_line_to(cr,x+.6,middle+.6);cairo_line_to(cr,x+2.8,middle+2.8);
	cairo_line_to(cr,x+6.2,middle+2.8);cairo_line_to(cr,x+8.4,middle+.6);cairo_line_to(cr,x+8.4,middle-1.5);
	cairo_move_to(cr,x+4.5,middle+2.8);cairo_line_to(cr,x+4.5,middle+5.4);
	cairo_move_to(cr,x+2.3,middle+5.4);cairo_line_to(cr,x+6.7,middle+5.4);
	cairo_stroke(cr);
	cairo_restore(cr);
}

static void camera_mark(cairo_t *cr,double left,double center) {
	cairo_save(cr);
	cairo_translate(cr,left,center);
	cairo_scale(cr,1.15,1.15);
	const double x=0,middle=0;
	shell_ink(cr,warn_ink(),1);
	struct shell_point body[8];
	shell_octagon(body,x,middle-4,9,8,1.5);
	shell_contour(cr,body,8,0);
	cairo_fill(cr);
	cairo_move_to(cr,x+10,middle-.9);cairo_line_to(cr,x+13.6,middle-3.8);
	cairo_line_to(cr,x+13.6,middle+3.8);cairo_line_to(cr,x+10,middle+.9);
	cairo_close_path(cr);
	cairo_fill(cr);
	cairo_restore(cr);
}

// A plate cut into the metal like the scales' slots. The open one is lit in
// the focus color, or in plain metal ink while the window has no focus.
// An engraved plate's outline; its lower wall catches the light.
static void plate_path(cairo_t *cr,double x,double y,double w,double h,double cut) {
	const struct point plate[]={{x+cut,y},{x+w,y},{x+w,y+h-cut},{x+w-cut,y+h},{x,y+h},{x,y+cut}};
	path(cr,plate,6);
}
static void draw_plate(cairo_t *cr,struct wlr_box b,unsigned rgb,const struct hull_ink *ink) {
	plate_path(cr,b.x+.8,b.y+1,b.width,b.height,TAB_CUT);
	shell_ink(cr,ink->lip,shell.machined?.7:.28);
	cairo_fill(cr);
	plate_path(cr,b.x,b.y,b.width,b.height,TAB_CUT);
	shell_ink(cr,rgb,1);
	cairo_fill(cr);
}
static unsigned plate_slot(const struct hull_ink *ink) {
	return shell_mix(ink->bottom,SHELL_BLACK,shell.machined?.34:.42);
}

// One window, or a stack of windows: what the scales measure. The lit segment
// is the choice in use.
static void draw_load_switch(cairo_t *cr,const struct window_chrome *c,struct wlr_box b,const struct hull_ink *ink) {
	if(!b.width) return;
	draw_plate(cr,b,plate_slot(ink),ink);
	const double each=(b.width-2*SWITCH_PAD)*.5,middle=b.y+b.height*.5;
	for(int i=0;i<2;i++) {
		const bool on=i==(c->look.load_switch==WINDOW_LOAD_TOTAL);
		const double x=b.x+SWITCH_PAD+i*each;
		if(on) {
			plate_path(cr,x,b.y+SWITCH_PAD,each,b.height-2*SWITCH_PAD,SWITCH_CUT);
			shell_ink(cr,ink->text,c->look.focused?1:.75);
			cairo_fill(cr);
		}
		// Whole pixels plus a half keep the thin outlines sharp.
		const double left=floor(x+each*.5-(i?6.5:5)),top=floor(middle-(i?5:4));
		if(i) {
			cairo_rectangle(cr,left+.5,top+3.5,9,7);
			cairo_move_to(cr,left+3.5,top+1.5);cairo_line_to(cr,left+3.5,top+.5);
			cairo_line_to(cr,left+12.5,top+.5);cairo_line_to(cr,left+12.5,top+7.5);
			cairo_line_to(cr,left+11.5,top+7.5);
		} else cairo_rectangle(cr,left+.5,top+.5,10,8);
		shell_ink(cr,on?shell.machined?SHELL_WHITE:ink->bottom:shell.machined?SHELL_WHITE:ink->text,on?1:.8);
		cairo_set_line_width(cr,1.2);
		cairo_stroke(cr);
	}
}

// ink is the label's strength; figure is the room a number has beside a title.
static void draw_tab(cairo_t *cr,const struct window_chrome *c,struct wlr_box b,const char *number,
		const char *title,bool open,bool attention,const struct hull_ink *ink,double fade,double figure) {
	const double x=b.x,w=b.width;
	const unsigned lit=c->look.focused?focus_ink():shell_mix(ink->text,ink->bottom,shell.machined?.25:.45);
	draw_plate(cr,b,open?lit:plate_slot(ink),ink);
	const unsigned rgb=open?shell.machined?SHELL_WHITE:shell_mix(shell.well,SHELL_BLACK,.4):
		shell.machined?SHELL_WHITE:ink->text;
	const double alpha=(open?1:shell.machined?1:c->look.focused?.78:.9)*fade;
	const double middle=b.y+b.height*.5;
	cairo_save(cr);
	plate_path(cr,x,b.y,w,b.height,TAB_CUT);
	cairo_clip(cr);
	double at=x+TAB_PAD,end=x+w-(title?TAB_CLOSE:0);
	if(!title) at=x;
	if(attention && w>=TAB_NUMBER+TAB_LAMP) {
		// A lamp on the dark slot keeps the warning tone in every pack.
		slant(cr,x+8,middle-3.5,9,7);
		shell_ink(cr,shell.warn,1);
		cairo_fill(cr);
		at=title?x+8+TAB_LAMP:x+14;
	}
	for(int part=0;part<2;part++) {
		const char *text=part?title:number;
		if(!text || !*text || end<=at) continue;
		PangoLayout *layout=text_layout(cr,CHIN_TEXT,open || !part);
		pango_layout_set_text(layout,text,-1);
		int tw,th;
		pango_layout_get_pixel_size(layout,&tw,&th);
		if(tw>end-at) {
			pango_layout_set_width(layout,(int)(end-at)*PANGO_SCALE);
			pango_layout_set_ellipsize(layout,PANGO_ELLIPSIZE_END);
		}
		shell_ink(cr,attention && !title && w<TAB_NUMBER+TAB_LAMP?shell.warn:rgb,part||!title?alpha:alpha*.75*figure);
		cairo_move_to(cr,!title?at+(end-at-tw)*.5:at,middle-th*.5);
		pango_cairo_show_layout(cr,layout);
		g_object_unref(layout);
		at+=TAB_FIGURE*figure;
	}
	if(title) {
		const double cross=x+w-TAB_CLOSE*.5-1,arm=3.2;
		cairo_move_to(cr,cross-arm,middle-arm);cairo_line_to(cr,cross+arm,middle+arm);
		cairo_move_to(cr,cross+arm,middle-arm);cairo_line_to(cr,cross-arm,middle+arm);
		shell_ink(cr,rgb,alpha*(open?.9:.8));
		cairo_set_line_width(cr,1.3);
		cairo_stroke(cr);
	}
	cairo_restore(cr);
}

static bool tab_titled(const struct window_chrome *c,const struct tab_row *row,int i) {
	return row->count>1 && (!row->numbers || (i==c->look.tab_open && row->box[i].width>=TAB_LEAST));
}

static void draw_tabs(cairo_t *cr,const struct window_chrome *c,const struct tab_row *row,const struct hull_ink *ink) {
	const int n=c->look.tab_count,open=c->look.tab_open;
	char number[16];
	if(row->count==1 && n>1) {
		bool attention=false;
		for(int i=0;i<n;i++) attention|=c->tabs[i].attention;
		snprintf(number,sizeof(number),"%d/%d",open+1,n);
		draw_tab(cr,c,row->box[0],number,NULL,true,false,ink,1,1);
		if(attention) {
			slant(cr,row->box[0].x+row->box[0].width-9,row->box[0].y+2,5,4);
			shell_ink(cr,warn_ink(),1);
			cairo_fill(cr);
		}
		return;
	}
	for(int i=0;i<row->count;i++) {
		snprintf(number,sizeof(number),"%d",i+1);
		// Halfway through a slide a closed tab changes its title for its number.
		// The open one makes room for its number.
		const bool titled=tab_titled(c,row,i),keeps=titled && i==open;
		draw_tab(cr,c,row->box[i],row->numbers || (keeps && row->figure>0)?number:NULL,titled?c->tabs[i].title:NULL,i==open,
			c->tabs[i].attention,ink,keeps?1:fabs(1-2*row->figure),row->figure);
	}
}

// App icon and name, then the title or a note, then the pin and capture marks.
static void identity(cairo_t *cr,const struct window_chrome *c,unsigned rgb) {
	const double middle=chin_middle(c);
	double x=chin_left(c);
	if(c->icon && !(c->media.shown && c->w<300)) {
		const int pixels=cairo_image_surface_get_width(c->icon);
		cairo_save(cr);
		cairo_translate(cr,x,middle-NAME_ICON*.5);
		cairo_scale(cr,(double)NAME_ICON/pixels,(double)NAME_ICON/pixels);
		cairo_set_source_surface(cr,c->icon,0,0);
		cairo_pattern_set_filter(cairo_get_source(cr),CAIRO_FILTER_GOOD);
		cairo_paint_with_alpha(cr,c->look.focused?1:.6);
		cairo_restore(cr);
		x+=NAME_ICON+NAME_GAP;
	}
	const bool deck=c->media.shown,slides=deck_slides(c);
	int space=name_room(c),note=deck_note_room(c);
	if(c->look.tab_count) {
		const struct hull_ink tone=hull_ink(c->look.lit,c->look.focused);
		const struct tab_row row=tabs_layout(c);
		if(row.name>=12) chin_text(cr,c,c->name,x,middle,row.name,true,rgb,1);
		draw_tabs(cr,c,&row,&tone);
		x=row.end+8;
		if(!deck || slides) note=row.note;
	} else if(c->note && slides) {
		const struct window_chrome plain=deck_rest(c,false);
		const int words=NOTE_LAMP+chin_text_width(cr,c->note);
		note=blend(MIN(MAX(NOTE_LAMP,name_room(&plain)),words),note,c->media.sunk);
	} else if(c->note && !deck && space>=NOTE_LAMP) {
		// A note keeps its words before the name keeps its own.
		note=MIN(space,NOTE_LAMP+chin_text_width(cr,c->note));
		space-=note+8;
	}
	if(!c->look.tab_count && space>=(note?24:12) && c->name && *c->name) {
		const int used=chin_text(cr,c,c->name,x,middle,space,true,rgb,1);
		x+=used+8;
		space-=used+8;
	}
	if(note) {
		slant(cr,x,middle-3.5,12,7);
		shell_ink(cr,warn_ink(),1);
		cairo_fill(cr);
		if(note>NOTE_LAMP) x+=NOTE_LAMP+chin_text(cr,c,c->note,x+NOTE_LAMP,middle,note-NOTE_LAMP,true,rgb,1)+8;
		else x+=NOTE_LAMP;
	} else if((!deck || slides) && !c->look.tab_count && c->title && space>=40) {
		const double here=slides?c->media.sunk:1;
		x+=(chin_text(cr,c,c->title,x,middle,space,false,rgb,(c->look.focused?.78:.9)*(slides?plain_ink(here):1))+8)*here;
	}
	if(c->look.pinned) {
		// Amber does not carry on light metal; the machined finish uses its primary.
		shell_ink(cr,shell.machined?shell.primary:shell.accent,1);
		cairo_set_line_width(cr,1.6);
		for(int i=0;i<3;i++) {
			cairo_move_to(cr,x+i*5,middle+3.5);
			cairo_line_to(cr,x+i*5+5,middle-3.5);
		}
		cairo_stroke(cr);
		x+=PIN_MARK_W;
	}
	if(c->look.microphone) {microphone_mark(cr,x,middle);x+=MIC_MARK_W;}
	if(c->look.camera) {camera_mark(cr,x,middle);x+=CAMERA_MARK_W;}
	if(c->transmit) transmit_badge(cr,x,middle);
}

// The group's number and its whole-group Minimize, at the hull's lower right.
static void draw_group_plate(cairo_t *cr,const struct window_chrome *c,const struct hull_ink *ink) {
	const struct wlr_box p=group_plate(c);
	if(!p.width) return;
	const double middle=chin_middle(c);
	shell_ink(cr,ink->line,.6);
	cairo_set_line_width(cr,1);
	cairo_move_to(cr,p.x+.5,middle-7);cairo_line_to(cr,p.x+.5,middle+7);
	cairo_stroke(cr);
	char label[32];
	snprintf(label,sizeof(label),"Group %u",c->look.group);
	PangoLayout *layout=text_layout(cr,12,true);
	pango_layout_set_width(layout,(p.width-CONTROL_W-8)*PANGO_SCALE);
	pango_layout_set_ellipsize(layout,PANGO_ELLIPSIZE_END);
	pango_layout_set_text(layout,label,-1);
	int height;
	pango_layout_get_pixel_size(layout,NULL,&height);
	const unsigned rgb=hull_ink(c->look.lit,c->look.lit).text;
	shell_ink(cr,rgb,.85);
	cairo_move_to(cr,p.x+8,middle-height*.5);
	pango_cairo_show_layout(cr,layout);
	g_object_unref(layout);
	button(cr,group_minimize(c),middle,2,rgb,false);
}

// Keycaps match the shell guides (see apps/panel/map-guide.c):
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

// Lay out "Key Label" items from x, dropping whole instructions from the end
// when they pass limit. Returns the used width; draws only when asked.
static int key_row(cairo_t *cr,const char *hints,int x,int limit,double y,unsigned label_ink,bool draw) {
	gchar *valid=g_utf8_make_valid(hints,-1);
	gchar **items=g_strsplit(valid,"|",8);
	g_free(valid);
	PangoLayout *layout=text_layout(cr,10,true);
	int text_h,used=0;
	pango_layout_set_text(layout,"Ag",-1);
	pango_layout_get_pixel_size(layout,NULL,&text_h);
	for(int i=0;items[i];i++) {
		char *split=strrchr(items[i],' ');
		if(!split) continue;
		*split='\0';
		const char *chord=items[i],*label=split+1;
		const int key_w=MAX(KEYCAP_MIN,text_width(layout,chord)+KEYCAP_PAD);
		const int label_w=text_width(layout,label),gap=used?KEYCAP_ITEM_GAP:0;
		if(used+gap+key_w+KEYCAP_LABEL_GAP+label_w>limit) break;
		int left=x+used+gap;
		used+=gap+key_w+KEYCAP_LABEL_GAP+label_w;
		if(!draw) continue;
		keycap(cr,left,y,key_w);
		ink(cr,shell.metal_ink);
		cairo_move_to(cr,left+(key_w-text_width(layout,chord))*.5,y+(KEYCAP_H-text_h)*.5);
		pango_cairo_show_layout(cr,layout);
		left+=key_w+KEYCAP_LABEL_GAP;
		ink(cr,label_ink);
		pango_layout_set_text(layout,label,-1);
		cairo_move_to(cr,left,y+(KEYCAP_H-text_h)*.5);
		pango_cairo_show_layout(cr,layout);
	}
	g_strfreev(items);
	g_object_unref(layout);
	return used;
}

// Media deck: a glass display seated in the lower edge, between the name and
// the actions.
// Pocket and controls share one layout for painting and hit testing.
enum { DECK_GAP=6, DECK_H=32, DECK_CUT=5, DECK_ART=24, DECK_WIDEST=640,
	DECK_BUTTON=24, DECK_KEY=40, DECK_TITLED=150, DECK_BUTTON_GAP=2, DECK_SEEK_BAND=7, DECK_BAR_PITCH=9 };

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

// Frame-local box of the pocket, or zero when no deck is shown. It sits in the
// middle of the frame unless the space beside the name is too short for that.
static struct wlr_box deck_box(const struct window_chrome *c) {
	if(!c->media.shown) return (struct wlr_box){0};
	if(deck_slides(c)) {
		// The deck stays centred on the edge and takes the room the tabs leave.
		const struct window_chrome rest=deck_rest(c,true);
		struct wlr_box b=deck_box(&rest);
		if(!b.width) return b;
		const int right=MIN(b.x+b.width,scales_layout(c).left-8);
		if(c->look.tab_count) {
			const struct tab_row row=tabs_layout(c);
			b.x=MAX(b.x,row.end+8+(row.note?row.note+8:0)+marks_width(c)+4);
		}
		b.width=MAX(0,right-b.x);
		b.y=(int)(chin_middle(c)-DECK_H*.5);
		return b;
	}
	const int note=deck_note_room(c);
	int left=chin_left(c)+(c->w<300?0:NAME_ICON+NAME_GAP)+(name_room(c)>0?name_room(c)+8:0)+
		(note?note+8:0)+marks_width(c)+4;
	int width=scales_layout(c).left-8-left;
	const int side=MAX(left,c->w-(left+width));
	if(c->w-2*side>=300) {left=side;width=c->w-2*side;}
	if(width>DECK_WIDEST) {left+=(width-DECK_WIDEST)/2;width=DECK_WIDEST;}
	// Beside tabs a deck too short for its title shrinks to the play key.
	if(c->look.tab_count && width<DECK_TITLED) {
		left+=width-DECK_KEY;
		width=width<DECK_KEY?0:DECK_KEY;
	}
	return (struct wlr_box){left,c->h-chrome_bottom(c)+DECK_GAP,MAX(width,0),DECK_H};
}

// Deck-local layout. Narrow decks drop the time, then the artwork, artist and
// skip keys, then the title; play or pause always stays.
static struct deck_layout deck_layout(const struct chrome_media *m,int width) {
	struct deck_layout l={0};
	const int full=m->rest?m->rest:width;
	l.tier=full>=360?3:full>=250?2:full>=DECK_TITLED?1:0;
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
	} else l.toggle=(struct wlr_box){width==DECK_KEY?(DECK_KEY-DECK_BUTTON)/2:x,y,DECK_BUTTON,DECK_BUTTON};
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
	PangoLayout *layout=text_layout(cr,size,semibold);
	pango_layout_set_ellipsize(layout,PANGO_ELLIPSIZE_END);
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
	const unsigned played=m->tinted?shell_mix(m->tint,SHELL_WHITE,.25):shell.focus;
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
		const unsigned glow=m->tinted?shell_mix(m->tint,SHELL_WHITE,.2):shell.focus;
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
		cairo_move_to(cr,l.text_x,second?DECK_H*.5-th:(DECK_H-th)*.5-1);
		pango_cairo_show_layout(cr,title);
		g_object_unref(title);
		if(second) {
			PangoLayout *artist=deck_text(cr,9.5,false);
			pango_layout_set_width(artist,(int)((l.text_r-l.text_x)*PANGO_SCALE));
			pango_layout_set_text(artist,m->artist,-1);
			shell_ink(cr,shell.text,.78);
			cairo_move_to(cr,l.text_x,DECK_H*.5-1);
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
			shell_ink(cr,shell_mix(glass_ink,SHELL_BLACK,.55),1);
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

// The milled collar that seats the deck, drawn with the lower edge's metal.
static void deck_recess(cairo_t *cr,const struct window_chrome *c) {
	const struct wlr_box b=deck_box(c);
	const double ink=deck_ink(c->media.sunk);
	if(!b.width || ink<=0 || (deck_slides(c) && !c->strips[DECK].pixels_w)) return;
	struct shell_point p[8];
	shell_octagon(p,b.x,b.y,b.width,b.height,DECK_CUT);
	if(ink<1) cairo_push_group(cr);
	if(shell.machined) {
		shell_bevel(cr,p,8,-1.6,0,hull_ink(c->look.lit,c->look.focused).bottom,true,.7,.5);
	} else {
		shell_contour(cr,p,8,-.5);
		shell_ink(cr,shell.edge,.45);
		cairo_set_line_width(cr,1);
		cairo_stroke(cr);
	}
	if(ink<1) {cairo_pop_group_to_source(cr);cairo_paint_with_alpha(cr,ink);}
}

// One bar of light along the bottom edge, as under the focused tray card.
static void light_bar(cairo_t *cr,const struct window_chrome *c) {
	const bool low=hull_bottom(c);
	const int left=low && hull_left(c)?CUT+3:WINDOW_CHROME_EDGE;
	const int right=c->w-(low && hull_right(c)?CUT+3:WINDOW_CHROME_EDGE);
	if(right<=left) return;
	cairo_rectangle(cr,left,c->h-LIGHT_BAR,right-left,LIGHT_BAR);
	shell_ink(cr,focus_ink(),1);
	cairo_fill(cr);
}

static void render(cairo_t *cr,struct window_chrome *c,int strip) {
	const struct hull_ink tone=hull_ink(c->look.lit,c->look.focused);
	const struct wlr_box b=hull(c);
	const int bottom=chrome_bottom(c),edge=WINDOW_CHROME_EDGE;
	const double open_w=c->w-2*edge,open_h=c->h-edge-bottom;
	if(strip>=WELL) {
		// A dark fillet behind each corner of the app, so a rounded window
		// never shows the wallpaper through its corners.
		const double x=strip==WELL||strip==WELL+2?edge:edge+open_w;
		const double y=strip<WELL+2?edge:edge+open_h;
		const double dx=x>edge?-CORNER_WELL:CORNER_WELL,dy=y>edge?-CORNER_WELL:CORNER_WELL;
		cairo_move_to(cr,x,y);cairo_line_to(cr,x+dx,y);cairo_line_to(cr,x,y+dy);
		cairo_close_path(cr);
		shell_ink(cr,shell.well,1);
		cairo_fill(cr);
		return;
	}
	struct shell_point p[8];
	contour(c,p);
	cairo_save(cr);
	shell_contour(cr,p,8,0);
	cairo_clip(cr);
	cairo_pattern_t *face=cairo_pattern_create_linear(0,b.y,0,b.y+b.height);
	shell_stop(face,0,tone.top,1);
	shell_stop(face,1,tone.bottom,1);
	cairo_set_source(cr,face);
	cairo_paint(cr);
	cairo_pattern_destroy(face);
	// Light catches the hull's upper lip and the floor of the opening.
	shell_contour(cr,p,8,1.5);
	cairo_save(cr);
	cairo_clip(cr);
	shell_contour(cr,p,8,1.5);
	cairo_set_line_width(cr,2);
	cairo_pattern_t *lip=cairo_pattern_create_linear(0,b.y,0,b.y+b.height);
	const double glint=c->look.lit?1:.5;
	shell_stop(lip,0,tone.lip,glint);
	shell_stop(lip,.6,tone.lip,glint*.4);
	shell_stop(lip,1,tone.lip,0);
	cairo_set_source(cr,lip);
	cairo_stroke(cr);
	cairo_pattern_destroy(lip);
	cairo_restore(cr);
	cairo_rectangle(cr,edge-1,c->h-bottom+1,open_w+2,1);
	shell_ink(cr,tone.lip,c->look.lit?.6:.35);
	cairo_fill(cr);
	// The opening drops into the dark well behind the app.
	cairo_rectangle(cr,edge-1,edge-1,open_w+2,open_h+2);
	shell_ink(cr,shell.well,1);
	cairo_fill(cr);
	cairo_restore(cr);
	shell_contour(cr,p,8,.5);
	shell_ink(cr,tone.line,shell.machined?.9:.7);
	cairo_set_line_width(cr,1);
	cairo_stroke(cr);
	if(strip!=BOTTOM && c->transmit) transmit_marks(cr,c);
	if(strip!=BOTTOM) return;
	deck_recess(cr,c);
	identity(cr,c,tone.text);
	const double middle=chin_middle(c);
	for(int i=0;i<4;i++) button(cr,control(c,i),middle,i,tone.text,
		(i==0&&c->look.floating)||(i==1&&c->look.maximized));
	const struct scales load=scales_layout(c);
	for(int i=0;i<3;i++) {
		const double ink=i==0?load.change_ink:i==1?load.cpu_ink:load.ram_ink;
		if(ink<1) cairo_push_group(cr);
		if(i==0) draw_load_switch(cr,c,load.change,&tone);
		else if(i==1) draw_scale(cr,c,load.cpu,"CPU",c->look.cpu,c->look.cpu_high,c->look.cpu_hot,&tone);
		else draw_scale(cr,c,load.ram,"RAM",c->look.ram,c->look.ram_high,c->look.ram_hot,&tone);
		if(ink<1) {cairo_pop_group_to_source(cr);cairo_paint_with_alpha(cr,ink);}
	}
	draw_group_plate(cr,c,&tone);
	if(c->look.resizable) {
		shell_ink(cr,tone.text,.8);
		cairo_set_line_width(cr,1.3);
		cairo_move_to(cr,c->w-15,c->h-6);cairo_line_to(cr,c->w-7,c->h-14);
		cairo_move_to(cr,c->w-10,c->h-6);cairo_line_to(cr,c->w-7,c->h-9);
		cairo_stroke(cr);
	}
	if(c->look.focused) light_bar(cr,c);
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

bool window_chrome_count_tile(struct wlr_scene_buffer *scene,double scale,int count) {
	const int width=WINDOW_TAB_COUNT_W,height=WINDOW_TAB_COUNT_H;
	const int w=(int)ceil(width*scale),h=(int)ceil(height*scale);
	cairo_surface_t *image=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,w,h);
	cairo_t *cr=cairo_create(image);
	cairo_scale(cr,(double)w/width,(double)h/height);
	const double i=.5,cut=4;
	const struct point plate[]={{cut,i},{width-i,i},{width-i,height-cut},{width-cut,height-i},{i,height-i},{i,cut}};
	path(cr,plate,6);
	shell_ink(cr,shell.glass,1);
	cairo_fill_preserve(cr);
	shell_ink(cr,shell.edge,1);
	cairo_set_line_width(cr,1);
	cairo_stroke(cr);
	char text[16];
	snprintf(text,sizeof(text),"%d",count);
	PangoLayout *layout=text_layout(cr,10,true);
	pango_layout_set_text(layout,text,-1);
	int tw,th;
	pango_layout_get_pixel_size(layout,&tw,&th);
	shell_ink(cr,shell.text,1);
	cairo_move_to(cr,(width-tw)*.5,(height-th)*.5);
	pango_cairo_show_layout(cr,layout);
	g_object_unref(layout);
	struct chrome_pixels *pixels=finish_pixels(cr,image,w,h);
	if(!pixels) return false;
	wlr_scene_buffer_set_buffer(scene,&pixels->buffer);
	wlr_buffer_drop(&pixels->buffer);
	wlr_scene_buffer_set_dest_size(scene,width,height);
	return true;
}

enum { PICK_ARM=28, PICK_LINE=2, PICK_GAP=3, PICK_TAG_H=22, PICK_TAG_MAX=420, PICK_GUIDE_H=30 };

static void pick_guide(cairo_t *cr,int width,int bottom) {
	static const char *const items[][2]={{"Click","Pick"},{"Tab","Next window"},{"Esc","Cancel"}};
	PangoLayout *title=text_layout(cr,12,true),*keys=text_layout(cr,10,true);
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
			PangoLayout *layout=text_layout(cr,12,true);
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
	PangoLayout *layout=text_layout(cr,13,true);
	pango_layout_set_ellipsize(layout,PANGO_ELLIPSIZE_END);
	pango_layout_set_width(layout,(width-2*WINDOW_RETURN_PAD)*PANGO_SCALE);
	pango_layout_set_text(layout,line,-1);
	ink(cr,shell.text);
	cairo_move_to(cr,WINDOW_RETURN_PAD,bottom-WINDOW_RETURN_FOOTER+5);
	pango_cairo_show_layout(cr,layout);
	g_object_unref(layout);
	layout=text_layout(cr,11,true);
	pango_layout_set_text(layout,"Return to maximized ↗",-1);
	ink(cr,shell.focus);
	cairo_move_to(cr,WINDOW_RETURN_PAD,bottom-WINDOW_RETURN_FOOTER+22);
	pango_cairo_show_layout(cr,layout);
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
	struct shell_point p[8];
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

// The key tab only informs; clicks reach the app under it.
static bool no_input(struct wlr_scene_buffer *buffer,double *sx,double *sy) {
	(void)buffer;(void)sx;(void)sy;
	return false;
}

static void crop(struct window_chrome *c) {
	for (int i=0;i<BUFFERS;i++) {
		struct chrome_strip *s=&c->strips[i];
		struct wlr_box visible=s->box;
		if(i==KEYS) {
			// The tab rises out of the lower edge, so only its risen part shows.
			const int risen=c->keys.risen;
			const bool up=s->pixels_w>0 && !c->clipped && risen>0;
			wlr_scene_node_set_enabled(&s->scene->node,up);
			if(!up) continue;
			const struct wlr_fbox part={0,0,s->pixels_w,(double)s->pixels_h*risen/KEYS_H};
			wlr_scene_node_set_position(&s->scene->node,s->box.x,s->box.y);
			wlr_scene_buffer_set_dest_size(s->scene,s->box.width,risen);
			wlr_scene_buffer_set_source_box(s->scene,&part);
			continue;
		}
		bool show=s->pixels_w>0 && (!c->clipped || wlr_box_intersection(&visible,&s->box,&c->aperture));
		const bool slides=i==DECK && deck_slides(c);
		if(slides && show) {
			// The edge is not deep enough yet: keep the deck off the app and the light.
			const int bottom=chrome_bottom(c);
			const struct wlr_box band={0,c->h-bottom+1,c->w,bottom-1-LIGHT_BAR},part=visible;
			show=wlr_box_intersection(&visible,&part,&band);
		}
		if(i==DECK) wlr_scene_buffer_set_opacity(s->scene,(float)deck_ink(c->media.sunk));
		wlr_scene_node_set_enabled(&s->scene->node,show);
		if (!show) continue;
		double sx=(double)s->pixels_w/s->box.width,sy=(double)s->pixels_h/s->box.height;
		struct wlr_fbox src={(visible.x-s->box.x)*sx,(visible.y-s->box.y)*sy,visible.width*sx,visible.height*sy};
		wlr_scene_node_set_position(&s->scene->node,visible.x,visible.y);
		wlr_scene_buffer_set_dest_size(s->scene,visible.width,visible.height);
		wlr_scene_buffer_set_source_box(s->scene,c->clipped || slides?&src:NULL);
	}
}

struct window_chrome *window_chrome_create(struct wlr_scene_tree *parent) {
	struct window_chrome *c=calloc(1,sizeof(*c));
	if (!c) return NULL;
	c->media.pointer=-1;
	c->tree=wlr_scene_tree_create(parent);
	if (!c->tree) { free(c);return NULL; }
	c->under=wlr_scene_tree_create(parent);
	if (!c->under) { window_chrome_destroy(c);return NULL; }
	wlr_scene_node_lower_to_bottom(&c->under->node);
	window_chrome_show(c,false);
	for (int i=0;i<BUFFERS;i++) {
		struct wlr_scene_buffer *s=wlr_scene_buffer_create(i>=WELL?c->under:c->tree,NULL);
		if (!s) { window_chrome_destroy(c);return NULL; }
		c->strips[i].scene=s;
		s->node.data=c;
		s->point_accepts_input=i==KEYS?no_input:accepts_input;
	}
	return c;
}

void window_chrome_destroy(struct window_chrome *c) {
	if (!c) return;
	wlr_scene_node_destroy(&c->tree->node);
	if(c->under) wlr_scene_node_destroy(&c->under->node);
	g_free(c->name);
	g_free(c->title);
	g_free(c->note);
	for(int i=0;i<WINDOW_TABS;i++) g_free(c->tabs[i].title);
	g_free(c->keys.hints);
	if(c->icon) cairo_surface_destroy(c->icon);
	free(c->media.title);
	free(c->media.artist);
	if(c->media.art) cairo_surface_destroy(c->media.art);
	free(c);
}

// Repaint the deck buffer alone; the metal and its collar stay retained.
static void paint_deck(struct window_chrome *c) {
	struct chrome_strip *s=&c->strips[DECK];
	const struct wlr_box b=deck_box(c);
	c->media.rest=0;
	bool holds=b.width>=DECK_KEY;
	if(holds && deck_slides(c)) {
		const struct window_chrome rest=deck_rest(c,true);
		c->media.rest=deck_box(&rest).width;
		const struct deck_layout l=deck_layout(&c->media,b.width);
		holds=deck_ink(c->media.sunk)>0 && l.text_r>=l.text_x;
	}
	if(!holds || !c->scale) {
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
	const bool step=d->shown && (d->sunk!=m->sunk || d->leaving!=m->leaving);
	// The next update draws the step, with the deck.
	c->stale|=step;
	if(m->leaving) {
		if(d->shown) {d->sunk=m->sunk;d->leaving=true;}
		return;
	}
	d->leaving=false;
	d->sunk=shown?m->sunk:0;
	if(d->shown!=shown) {
		d->shown=shown;
		// The lower edge changes height: repaint every strip at the next update.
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
	if(shown && !step && c->theme_generation) paint_deck(c);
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

bool window_chrome_show(struct window_chrome *c,bool shown) {
	if (!c) return false;
	const bool was=c->tree->node.enabled;
	wlr_scene_node_set_enabled(&c->tree->node,shown);
	wlr_scene_node_set_enabled(&c->under->node,shown);
	return was;
}

void window_chrome_clip(struct window_chrome *c,const struct wlr_box *clip) {
	if (!c || (!clip&&!c->clipped) ||
		(clip&&c->clipped&&memcmp(&c->aperture,clip,sizeof(*clip))==0)) return;
	c->clipped=clip!=NULL;
	if (clip) c->aperture=*clip;
	crop(c);
}

void window_chrome_icon(struct window_chrome *c,struct wlr_buffer *icon,uint64_t serial) {
	if(!c || c->icon_serial==serial) return;
	c->icon_serial=serial;
	if(c->icon) cairo_surface_destroy(c->icon);
	c->icon=NULL;
	c->stale=true;
	void *data;
	uint32_t format;
	size_t stride;
	if(!icon || !wlr_buffer_begin_data_ptr_access(icon,WLR_BUFFER_DATA_PTR_ACCESS_READ,&data,&format,&stride)) return;
	if(format==DRM_FORMAT_ARGB8888 && icon->width==icon->height) {
		cairo_surface_t *copy=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,icon->width,icon->height);
		if(cairo_surface_status(copy)==CAIRO_STATUS_SUCCESS) {
			unsigned char *rows=cairo_image_surface_get_data(copy);
			const int step=cairo_image_surface_get_stride(copy);
			for(int y=0;y<icon->height;y++)
				memcpy(rows+y*step,(const unsigned char *)data+y*stride,(size_t)icon->width*4);
			cairo_surface_mark_dirty(copy);
			c->icon=copy;
		} else cairo_surface_destroy(copy);
	}
	wlr_buffer_end_data_ptr_access(icon);
}

static bool same_look(const struct window_frame *a,const struct window_frame *b) {
	return a->focused==b->focused && a->pinned==b->pinned && a->float_action==b->float_action &&
		a->floating==b->floating && a->maximized==b->maximized && a->small_actions==b->small_actions &&
		a->minimize==b->minimize && a->resizable==b->resizable &&
		a->tab_count==b->tab_count && a->tab_open==b->tab_open &&
		a->group==b->group && a->cpu==b->cpu && a->ram==b->ram &&
		a->load==b->load && a->load_switch==b->load_switch && a->cpu_high==b->cpu_high && a->ram_high==b->ram_high &&
		a->cpu_hot==b->cpu_hot && a->ram_hot==b->ram_hot &&
		a->microphone==b->microphone && a->camera==b->camera;
}

static bool same_metal(const struct window_frame *a,const struct window_frame *b) {
	return a->lit==b->lit && a->hull_x==b->hull_x && a->hull_y==b->hull_y &&
		a->hull_w==b->hull_w && a->hull_h==b->hull_h;
}

// A repaired single line of at most 1024 bytes; NULL for an empty one.
static char *one_line(const char *text) {
	if(!text || !*text) return NULL;
	char *copy=g_strndup(text,1024),*line=g_utf8_make_valid(copy,-1);
	g_free(copy);
	for(char *at=line;*at;at++) if(*at=='\n' || *at=='\r' || *at=='\t') *at=' ';
	return line;
}

// Copy the frame's tabs; true when they match the drawn ones.
static bool tabs_read(const struct window_chrome *c,const struct window_frame *f,struct chrome_tab tabs[WINDOW_TABS]) {
	bool same=true;
	for(int i=0;i<f->tab_count;i++) {
		tabs[i].title=one_line(f->tabs[i].title);
		tabs[i].attention=f->tabs[i].attention;
		same&=g_strcmp0(tabs[i].title,c->tabs[i].title)==0 && tabs[i].attention==c->tabs[i].attention;
	}
	return same;
}
static void tabs_free(struct chrome_tab tabs[WINDOW_TABS]) {
	for(int i=0;i<WINDOW_TABS;i++) g_free(tabs[i].title);
}

// Widths the plates want, measured once here so hits and drawing agree. Text is
// up to a pixel wider at a fractional scale, so measure at the frame's own.
static void tabs_measure(struct window_chrome *c) {
	cairo_surface_t *probe=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,1,1);
	cairo_t *cr=cairo_create(probe);
	cairo_scale(cr,c->scale,c->scale);
	c->name_width=c->name?chin_text_width(cr,c->name)+1:0;
	c->note_width=c->note?chin_text_width(cr,c->note)+1:0;
	cairo_destroy(cr);
	cairo_surface_destroy(probe);
}

bool window_chrome_load_switch_fits(const struct window_chrome *c,const struct window_frame *f) {
	if(!c || !f) return false;
	struct window_chrome next=*c;
	next.look=*f;
	next.w=f->width;next.h=f->height;
	next.media.shown&=!next.media.leaving;
	next.media.sunk=0;
	next.note=f->note && *f->note?(char *)f->note:NULL;
	return scales_layout(&next).change.width>0;
}

void window_chrome_update(struct window_chrome *c,const struct window_frame *frame) {
	if(!c || !frame) return;
	struct window_frame checked=*frame;
	const struct window_frame *f=&checked;
	checked.tab_count=!frame->tabs || frame->tab_count<2?0:MIN(frame->tab_count,WINDOW_TABS);
	checked.tab_open=checked.tab_count?MAX(0,MIN(frame->tab_open,checked.tab_count-1)):0;
	const int w=f->width,h=f->height,edge=WINDOW_CHROME_EDGE,bottom=chrome_bottom(c);
	if(w<2*CUT+26 || h<edge+bottom+1 || w>16384 || h>16384) return;
	const double scale=isfinite(f->scale)?fmax(1,fmin(4,f->scale)):1;
	// A deeper lower edge leaves the upper one as it was.
	const bool sheet=c->theme_generation==shell_generation && c->w==w && c->h==h &&
		c->scale==scale && same_metal(&c->look,f),metal=sheet && c->bottom==bottom;
	char *line=one_line(f->name),*title=one_line(f->title),*note=one_line(f->note);
	struct chrome_tab tabs[WINDOW_TABS]={0};
	const bool same_tabs=tabs_read(c,f,tabs);
	if(metal && !c->stale && same_tabs && same_look(&c->look,f) && g_strcmp0(c->name,line)==0 &&
			g_strcmp0(c->title,title)==0 && g_strcmp0(c->note,note)==0) {
		g_free(line);g_free(title);g_free(note);tabs_free(tabs);
		return;
	}
	struct window_chrome next=*c;
	next.theme_generation=shell_generation;
	next.w=w;next.h=h;next.scale=scale;next.look=*f;next.bottom=bottom;
	next.look.name=next.look.title=next.look.note=NULL;
	next.look.tabs=NULL;
	next.name=line;next.title=title;next.note=note;
	memcpy(next.tabs,tabs,sizeof(tabs));
	if(f->tab_count) tabs_measure(&next);
	const int well=CORNER_WELL,low=h-bottom-well,far=w-edge-well;
	const struct wlr_box boxes[BUFFERS]={
		[TOP]={0,0,w,edge},[BOTTOM]={0,h-bottom,w,bottom},
		[LEFT]={0,edge,edge,h-edge-bottom},[RIGHT]={w-edge,edge,edge,h-edge-bottom},
		[WELL]={edge,edge,well,well},{far,edge,well,well},{edge,low,well,well},{far,low,well,well},
	};
	// The lower edge carries the name, marks, actions and light. Size, theme and
	// the metal's own tone reach every strip.
	const bool roomy=w>=2*(edge+well) && h>=edge+bottom+2*well;
	struct chrome_pixels *pixels[BUFFERS]={0};
	for (int i=0;i<BUFFERS;i++) {
		if(i==DECK || i==KEYS || (metal && i!=BOTTOM) || (sheet && i==TOP) || (i>=WELL && !roomy)) continue;
		pixels[i]=draw_strip(&next,boxes[i],i);
		if (pixels[i]) continue;
		for (int j=0;j<i;j++) if(pixels[j]) wlr_buffer_drop(&pixels[j]->buffer);
		g_free(line);g_free(title);g_free(note);tabs_free(tabs);
		return;
	}
	g_free(c->name);g_free(c->title);g_free(c->note);tabs_free(c->tabs);
	*c=next;
	c->stale=false;
	for (int i=0;i<BUFFERS;i++) {
		struct chrome_strip *s=&c->strips[i];
		if(i>=WELL && !roomy) s->pixels_w=s->pixels_h=0;
		if(!pixels[i]) continue;
		s->box=boxes[i];
		s->pixels_w=pixels[i]->buffer.width;
		s->pixels_h=pixels[i]->buffer.height;
		wlr_scene_buffer_set_buffer(s->scene,&pixels[i]->buffer);
		wlr_buffer_drop(&pixels[i]->buffer);
	}
	// Actions and marks move the deck, so it follows every lower-edge repaint.
	paint_deck(c);
}

// The key tab stands on the lower edge over the app, centred in the frame.
static struct chrome_pixels *draw_keys(const struct window_chrome *c,const char *hints,int *width) {
	cairo_surface_t *probe=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,1,1);
	cairo_t *measure=cairo_create(probe);
	const int limit=c->w-2*WINDOW_CHROME_EDGE-2*KEYS_PAD-16;
	const int used=key_row(measure,hints,0,limit,0,0,false);
	cairo_destroy(measure);
	cairo_surface_destroy(probe);
	if(!used) return NULL;
	const int span=used+2*KEYS_PAD;
	*width=span;
	const int w=(int)ceil(span*c->scale),h=(int)ceil(KEYS_H*c->scale);
	cairo_surface_t *image=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,w,h);
	cairo_t *cr=cairo_create(image);
	cairo_scale(cr,(double)w/span,(double)h/KEYS_H);
	const struct hull_ink tone=hull_ink(true,true);
	const double i=.5,k=KEYS_CUT-i*(2-M_SQRT2);
	cairo_move_to(cr,i,KEYS_H);cairo_line_to(cr,i,i+k);cairo_line_to(cr,i+k,i);
	cairo_line_to(cr,span-i-k,i);cairo_line_to(cr,span-i,i+k);cairo_line_to(cr,span-i,KEYS_H);
	shell_ink(cr,shell.machined?tone.bottom:tone.top,1);
	cairo_fill_preserve(cr);
	shell_ink(cr,tone.line,1);
	cairo_set_line_width(cr,1);
	cairo_stroke(cr);
	key_row(cr,hints,KEYS_PAD,limit,(KEYS_H-KEYCAP_H)*.5+1,tone.text,true);
	return finish_pixels(cr,image,w,h);
}

void window_chrome_keys(struct window_chrome *c,const char *hints,double risen) {
	if(!c) return;
	struct chrome_strip *s=&c->strips[KEYS];
	if(!hints || !*hints || !(risen>0) || !c->w) {
		if(!s->pixels_w) return;
		s->pixels_w=s->pixels_h=0;
		g_free(c->keys.hints);
		c->keys.hints=NULL;
		crop(c);
		return;
	}
	if(!c->keys.hints || strcmp(c->keys.hints,hints)!=0 || c->keys.w!=c->w ||
			c->keys.scale!=c->scale || c->keys.generation!=shell_generation) {
		int width=0;
		struct chrome_pixels *pixels=draw_keys(c,hints,&width);
		g_free(c->keys.hints);
		c->keys.hints=g_strdup(hints);
		c->keys.w=c->w;c->keys.scale=c->scale;c->keys.generation=shell_generation;
		c->keys.width=width;
		s->pixels_w=s->pixels_h=0;
		if(pixels) {
			s->pixels_w=pixels->buffer.width;s->pixels_h=pixels->buffer.height;
			wlr_scene_buffer_set_buffer(s->scene,&pixels->buffer);
			wlr_buffer_drop(&pixels->buffer);
		}
	}
	c->keys.risen=(int)lround(KEYS_H*fmin(1,risen));
	s->box=(struct wlr_box){(c->w-c->keys.width)/2,c->h-chrome_bottom(c)-c->keys.risen,c->keys.width,KEYS_H};
	crop(c);
}

void window_chrome_cover(struct window_chrome *c,struct wlr_scene_node *node) {
	if(c && node->parent==c->tree->node.parent) wlr_scene_node_place_below(node,&c->tree->node);
}

bool window_chrome_owns_node(const struct window_chrome *c,const struct wlr_scene_node *node) {
	return c && node && (node->parent==c->tree || node->parent==c->under);
}

int window_chrome_tab_at(const struct window_chrome *c,double x,double y) {
	if(!c || !c->look.tab_count || y<c->h-chrome_bottom(c) || y>=c->h) return -1;
	const struct tab_row row=tabs_layout(c);
	// The target is as tall as the edge; the gap between two plates is split.
	for(int i=0;i<row.count;i++)
		if(x>=row.box[i].x-1.5 && x<row.box[i].x+row.box[i].width+1.5)
			return row.count==1?(c->look.tab_open+1)%c->look.tab_count:i;
	return -1;
}

bool window_chrome_tab_close_at(const struct window_chrome *c,double x,double y) {
	const int i=window_chrome_tab_at(c,x,y);
	if(i<0) return false;
	const struct tab_row row=tabs_layout(c);
	return i<row.count && tab_titled(c,&row,i) && x>=row.box[i].x+row.box[i].width-TAB_CLOSE;
}

enum window_chrome_hit window_chrome_hit_at(const struct window_chrome *c,double x,double y) {
	if (!c||!c->tree->node.enabled||x<0||y<0||x>=c->w||y>=c->h||
			(c->clipped&&!inside(c->aperture,x,y))) return WINDOW_CHROME_NONE;
	if (c->look.resizable&&x>=c->w-WINDOW_CHROME_GRIP&&y>=c->h-WINDOW_CHROME_GRIP&&
			(x>=c->w-WINDOW_CHROME_EDGE||y>=c->h-chrome_bottom(c))) return WINDOW_CHROME_RESIZE;
	if (!painted(c,x,y)) return WINDOW_CHROME_NONE;
	for (int i=0;i<4;i++)
		if (inside(control(c,i),x,y)) return (enum window_chrome_hit)(WINDOW_CHROME_FLOAT+i);
	if(inside(group_minimize(c),x,y)) return WINDOW_CHROME_GROUP_MINIMIZE;
	const struct wlr_box deck=deck_box(c);
	if(inside(deck,x,y) && c->strips[DECK].pixels_w && !c->media.leaving) {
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
	if(window_chrome_tab_at(c,x,y)>=0) return WINDOW_CHROME_TAB;
	struct wlr_box change=scales_layout(c).change;
	if(change.width) {
		// The target is as tall as the lower edge, like the actions.
		change.y=c->h-chrome_bottom(c);change.height=chrome_bottom(c);
		if(inside(change,x,y)) return WINDOW_CHROME_LOAD_SWITCH;
	}
	// The lower edge is the move handle, and so is the slim upper edge.
	if (y<WINDOW_CHROME_EDGE || y>=c->h-chrome_bottom(c)) return WINDOW_CHROME_TITLE;
	if (x<WINDOW_CHROME_EDGE || x>=c->w-WINDOW_CHROME_EDGE) return WINDOW_CHROME_FRAME;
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
		PangoLayout *layout=text_layout(cr,12,true);
		pango_layout_set_ellipsize(layout,PANGO_ELLIPSIZE_END);
		pango_layout_set_width(layout,text_width*PANGO_SCALE);
		pango_layout_set_text(layout,title,-1);
		int th;
		pango_layout_get_pixel_size(layout,NULL,&th);
		cairo_move_to(cr,28,y-th*.5);
		pango_cairo_show_layout(cr,layout);
		g_object_unref(layout);
	}
	struct chrome_pixels *pixels=finish_pixels(cr,image,pw,ph);
	if(!pixels) return false;
	wlr_scene_buffer_set_buffer(target,&pixels->buffer);
	wlr_buffer_drop(&pixels->buffer);
	wlr_scene_buffer_set_dest_size(target,width,height);
	return true;
}
