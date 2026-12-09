//go:build linux && cgo && panel

#include "../../internal/shellpaint/paint.h"
#include "map-guide.h"
#include "map-pointer.h"
#include "map-tag.h"
#include "shell-type.h"
#include <math.h>

static void ink(cairo_t *cr,unsigned rgb) {
	cairo_set_source_rgb(cr,((rgb>>16)&255)/255.,((rgb>>8)&255)/255.,(rgb&255)/255.);
}
static void face(cairo_t *cr,double w,double h,double cut,double inset) {
	double l=inset,r=w-inset,t=inset,b=h-inset;
	cut-=inset*(2.-G_SQRT2);
	cairo_new_path(cr);
	cairo_move_to(cr,l+cut,t);cairo_line_to(cr,r-cut,t);
	cairo_line_to(cr,r,t+cut);cairo_line_to(cr,r,b-cut);
	cairo_line_to(cr,r-cut,b);cairo_line_to(cr,l+cut,b);
	cairo_line_to(cr,l,b-cut);cairo_line_to(cr,l,t+cut);
	cairo_close_path(cr);
}
void guide_key_face(cairo_t *cr,double w,double h,double cut,gboolean active) {
	if(shell.machined && !active) {
		shell_keycap(cr,0,0,w,h);
		return;
	}
	face(cr,w,h,cut,.5);
	ink(cr,active?shell.header:shell.metal);
	cairo_fill_preserve(cr);
	ink(cr,active?shell.focus:shell.edge);
	cairo_set_line_width(cr,1);
	cairo_stroke(cr);
}
static void key(cairo_t *cr,PangoLayout *layout,int x,int y,int width,const char *text,gboolean active) {
	cairo_save(cr);cairo_translate(cr,x,y);
	guide_key_face(cr,width,17,4,active);
	pango_layout_set_text(layout,text,-1);
	int w,h;pango_layout_get_pixel_size(layout,&w,&h);
	ink(cr,active?shell.focus:shell.metal_ink);
	cairo_move_to(cr,(width-w)*.5,(17-h)*.5);
	pango_cairo_show_layout(cr,layout);
	cairo_restore(cr);
}
static void legend(cairo_t *cr,PangoLayout *layout,int x,int y,const char *label) {
	ink(cr,shell.text);
	pango_layout_set_text(layout,label,-1);
	cairo_move_to(cr,x,y+2);
	pango_cairo_show_layout(cr,layout);
}

void slash_guide_draw(cairo_t *cr,int width) {
	const int span=217;
	if(width<span) return;
	PangoLayout *layout=pango_cairo_create_layout(cr);
	PangoFontDescription *font=shell_font_description(NULL,10,PANGO_WEIGHT_SEMIBOLD);
	pango_layout_set_font_description(layout,font);pango_font_description_free(font);
	int x=width-span;
	key(cr,layout,x,1,23,"↑",FALSE);
	key(cr,layout,x+27,1,23,"↓",FALSE);
	key(cr,layout,x+54,1,33,"Tab",FALSE);
	key(cr,layout,x+91,1,38,"Enter",FALSE);
	key(cr,layout,x+133,1,48,"⌫ Term",FALSE);
	key(cr,layout,x+185,1,32,"Esc",FALSE);
	g_object_unref(layout);
}

// One Slash term chosen from the list, read as a path segment: lettering
// and a trailing chevron, no box. The marked term is the one Backspace
// removes next; it takes the focus signal and a short underline.
void slash_term_draw(cairo_t *cr,PangoLayout *layout,int width,int height,int sep,gboolean module,gboolean marked) {
	int w,h;pango_layout_get_pixel_size(layout,&w,&h);
	ink(cr,marked?shell.focus:module?shell.accent:shell.text);
	cairo_move_to(cr,0,(height-h)*.5);
	pango_cairo_show_layout(cr,layout);
	if(marked) cairo_rectangle(cr,0,height-4,w,2),cairo_fill(cr);
	// Chevron centred in the separator gap.
	double cx=width-sep*.5,cy=height*.5;
	cairo_move_to(cr,cx-1.5,cy-3.5);cairo_line_to(cr,cx+1.5,cy);cairo_line_to(cr,cx-1.5,cy+3.5);
	shell_ink(cr,shell.edge,.85);
	cairo_set_line_width(cr,1.2);
	cairo_set_line_join(cr,CAIRO_LINE_JOIN_MITER);
	cairo_stroke(cr);
}

// The fitted well that holds the Slash glyph at the left of the prompt.
// cut is already the parallel inset of the pane's corner for this gap.
void slash_pocket_draw(cairo_t *cr,PangoLayout *layout,int size,double cut) {
	face(cr,size,size,cut,.5);
	ink(cr,shell.well);
	cairo_fill_preserve(cr);
	shell_ink(cr,shell.edge,.5);
	cairo_set_line_width(cr,1);
	cairo_stroke(cr);
	pango_layout_set_text(layout,"/",-1);
	int w,h;pango_layout_get_pixel_size(layout,&w,&h);
	ink(cr,shell.accent);
	cairo_move_to(cr,(size-w)*.5,(size-h)*.5);
	pango_cairo_show_layout(cr,layout);
}

// Enter at the right of the prompt. It lights only when Enter runs a
// command now; otherwise Enter completes the selected row.
void slash_enter_draw(cairo_t *cr,PangoLayout *layout,int width,int height,gboolean live) {
	face(cr,width,height,4,.5);
	ink(cr,shell.well);
	cairo_fill_preserve(cr);
	if(live) ink(cr,shell.focus);else shell_ink(cr,shell.edge,.6);
	cairo_set_line_width(cr,1);
	cairo_stroke(cr);
	pango_layout_set_text(layout,"Enter",-1);
	int w,h;pango_layout_get_pixel_size(layout,&w,&h);
	if(live) ink(cr,shell.focus);else shell_ink(cr,shell.text,.7);
	cairo_move_to(cr,(width-w)*.5,(height-h)*.5);
	pango_cairo_show_layout(cr,layout);
}

// Mission Log: A/D change day; L, its opener, or Esc closes.
void mission_log_guide_draw(cairo_t *cr,int width) {
	if(width<160) return;
	PangoLayout *layout=pango_cairo_create_layout(cr);
	PangoFontDescription *font=shell_font_description(NULL,10,PANGO_WEIGHT_SEMIBOLD);
	pango_layout_set_font_description(layout,font);pango_font_description_free(font);
	key(cr,layout,0,1,19,"A",FALSE);
	key(cr,layout,22,1,19,"D",FALSE);
	key(cr,layout,width-56,1,20,"L",FALSE);
	key(cr,layout,width-32,1,32,"Esc",FALSE);
	g_object_unref(layout);
}

// Readout boards: A/D change the calendar month; Esc closes either board.
void readout_board_guide_draw(cairo_t *cr,int width,gboolean calendar) {
	if(width<120) return;
	PangoLayout *layout=pango_cairo_create_layout(cr);
	PangoFontDescription *font=shell_font_description(NULL,10,PANGO_WEIGHT_SEMIBOLD);
	pango_layout_set_font_description(layout,font);pango_font_description_free(font);
	if(calendar) {
		key(cr,layout,0,1,19,"A",FALSE);
		key(cr,layout,22,1,19,"D",FALSE);
		legend(cr,layout,47,1,"Month");
	}
	pango_layout_set_text(layout,"Close",-1);
	int close_width;pango_layout_get_pixel_size(layout,&close_width,NULL);
	key(cr,layout,width-close_width-38,1,32,"Esc",FALSE);
	legend(cr,layout,width-close_width,1,"Close");
	g_object_unref(layout);
}

// Load bay: W/S row, A/D sort, Space switches apps and processes, T terminal.
void load_bay_guide_draw(cairo_t *cr,int width,gboolean apps) {
	if(width<120) return;
	PangoLayout *layout=pango_cairo_create_layout(cr);
	PangoFontDescription *font=shell_font_description(NULL,10,PANGO_WEIGHT_SEMIBOLD);
	pango_layout_set_font_description(layout,font);pango_font_description_free(font);
	key(cr,layout,0,1,19,"W",FALSE);
	key(cr,layout,22,1,19,"S",FALSE);
	legend(cr,layout,47,1,"Row");
	if(width>=190) {
		key(cr,layout,80,1,19,"A",FALSE);
		key(cr,layout,102,1,19,"D",FALSE);
		legend(cr,layout,127,1,"Sort");
	}
	if(width>=300) {
		key(cr,layout,162,1,40,"Space",FALSE);
		legend(cr,layout,208,1,apps?"Processes":"Apps");
	}
	g_object_unref(layout);
}

void notification_log_guide_draw(cairo_t *cr,int width) {
	if(width<180) return;
	PangoLayout *layout=pango_cairo_create_layout(cr);
	PangoFontDescription *font=shell_font_description(NULL,10,PANGO_WEIGHT_SEMIBOLD);
	pango_layout_set_font_description(layout,font);pango_font_description_free(font);
	const char *directions[]={"W","A","S","D"};
	for(int i=0;i<4;i++) key(cr,layout,i*22,1,19,directions[i],FALSE);
	if(width>=445) {
		legend(cr,layout,92,1,"Move focus");
		key(cr,layout,158,1,62,"Backspace",FALSE);
		legend(cr,layout,226,1,"Delete");
		key(cr,layout,278,1,104,"Shift + Backspace",FALSE);
		legend(cr,layout,388,1,"Delete all");
		key(cr,layout,0,21,44,"Space",FALSE);
		legend(cr,layout,50,21,"Details");
		key(cr,layout,99,21,43,"Enter",FALSE);
		legend(cr,layout,148,21,"Mark read");
		key(cr,layout,207,21,81,"Shift + Enter",FALSE);
		legend(cr,layout,294,21,"Mark all read");
	} else if(width>=272) {
		key(cr,layout,94,1,62,"Backspace",FALSE);
		key(cr,layout,162,1,104,"Shift + Backspace",FALSE);
		key(cr,layout,0,21,44,"Space",FALSE);
		key(cr,layout,50,21,43,"Enter",FALSE);
		key(cr,layout,99,21,81,"Shift + Enter",FALSE);
	} else {
		key(cr,layout,87,1,44,"Space",FALSE);
		key(cr,layout,137,1,43,"Enter",FALSE);
		key(cr,layout,0,21,62,"Backspace",FALSE);
		key(cr,layout,68,21,104,"Shift + Backspace",FALSE);
		key(cr,layout,0,41,81,"Shift + Enter",FALSE);
	}
	g_object_unref(layout);
}

void notification_log_close_guide_draw(cairo_t *cr,int width) {
	if(width<80) return;
	PangoLayout *layout=pango_cairo_create_layout(cr);
	PangoFontDescription *font=shell_font_description(NULL,10,PANGO_WEIGHT_SEMIBOLD);
	pango_layout_set_font_description(layout,font);pango_font_description_free(font);
	key(cr,layout,width-56,1,20,"N",FALSE);
	key(cr,layout,width-32,1,32,"Esc",FALSE);
	g_object_unref(layout);
}

// The Home guide shows what applies now: the daily keys while nothing is
// selected, and the selection's keys while a ship is. D, L, T, R and G keep
// working; Slash and ? list them with every other command.
struct guide_item { const char *key,*caption; };
static const struct guide_item fleet_keys[]={{"/","Slash"},{"Tab","Fleet"},{"2–9","Connect"},{"C","Comms"},{"?","Keys"}};
static const struct guide_item ship_keys[]={{"↵","Connect"},{"Space","Detail"},{"/","Slash"},{"Esc","Clear"}};
enum { GUIDE_ITEMS=5, GUIDE_CAP=18, GUIDE_CAP_PAD=5, GUIDE_CAP_CUT=3, GUIDE_CAPTION_GAP=6, GUIDE_ITEM_GAP=14, GUIDE_PAD=6, GUIDE_CUT=5 };

// Linear metrics: the width native.c reserves matches the painted width at
// any output scale.
static void linear_metrics(PangoContext *context) {
	cairo_font_options_t *options=cairo_font_options_create();
	const cairo_font_options_t *now=pango_cairo_context_get_font_options(context);
	if(now) cairo_font_options_merge(options,now);
	cairo_font_options_set_hint_metrics(options,CAIRO_HINT_METRICS_OFF);
	pango_cairo_context_set_font_options(context,options);
	cairo_font_options_destroy(options);
	pango_context_set_round_glyph_positions(context,FALSE);
}
static PangoLayout *guide_layout(cairo_t *cr,double size,PangoWeight weight) {
	static PangoContext *measure;
	PangoLayout *layout;
	if(cr) {
		layout=pango_cairo_create_layout(cr);
		linear_metrics(pango_layout_get_context(layout));
		pango_layout_context_changed(layout);
	} else {
		if(!measure) {
			measure=pango_font_map_create_context(pango_cairo_font_map_get_default());
			linear_metrics(measure);
		}
		layout=pango_layout_new(measure);
	}
	PangoFontDescription *font=shell_font_description(NULL,size,weight);
	pango_layout_set_font_description(layout,font);pango_font_description_free(font);
	return layout;
}

// Item widths (keycap, gap, caption) and keycap widths for the shown keys;
// returns the count. A keycap is as wide as its legend needs.
static int guide_items(int context,int *widths,int *caps,const struct guide_item **items) {
	const gboolean ship=(context&HOME_GUIDE_SHIP)!=0;
	const struct guide_item *list=ship?ship_keys:fleet_keys;
	const int count=ship?(int)G_N_ELEMENTS(ship_keys):(int)G_N_ELEMENTS(fleet_keys);
	PangoLayout *glyph=guide_layout(NULL,11,PANGO_WEIGHT_SEMIBOLD),*label=guide_layout(NULL,12,PANGO_WEIGHT_NORMAL);
	int n=0;
	for(int i=0;i<count;i++) {
		if(g_str_equal(list[i].key,"C") && !(context&HOME_GUIDE_COMMS)) continue;
		int w,h;
		pango_layout_set_text(glyph,list[i].key,-1);
		pango_layout_get_pixel_size(glyph,&w,&h);
		caps[n]=MAX(GUIDE_CAP,w+2*GUIDE_CAP_PAD);
		pango_layout_set_text(label,list[i].caption,-1);
		pango_layout_get_pixel_size(label,&w,&h);
		widths[n]=caps[n]+GUIDE_CAPTION_GAP+w;
		items[n++]=&list[i];
	}
	g_object_unref(glyph);
	g_object_unref(label);
	return n;
}

// Wrap the items into rows no wider than width: row[i] is item i's row,
// x[i] its left edge. Returns the widest row, and the row count in rows.
static int guide_wrap(int width,int n,const int *widths,int *row,int *x,int *rows) {
	int r=0,at=GUIDE_PAD,widest=0;
	for(int i=0;i<n;i++) {
		if(at>GUIDE_PAD && at+widths[i]+GUIDE_PAD>width) {r++;at=GUIDE_PAD;}
		row[i]=r;x[i]=at;
		at+=widths[i];
		widest=MAX(widest,at+GUIDE_PAD);
		at+=GUIDE_ITEM_GAP;
	}
	*rows=r+1;
	return widest;
}

int home_guide_width(int available,int context) {
	int widths[GUIDE_ITEMS],caps[GUIDE_ITEMS],row[GUIDE_ITEMS],x[GUIDE_ITEMS],rows;
	const struct guide_item *items[GUIDE_ITEMS];
	int n=guide_items(context,widths,caps,items);
	int widest=guide_wrap(available,n,widths,row,x,&rows);
	// Two keys must share the first row.
	if(n<2 || row[1]!=0 || widest>available) return 0;
	return widest;
}

int home_guide_height(int width,int context) {
	int widths[GUIDE_ITEMS],caps[GUIDE_ITEMS],row[GUIDE_ITEMS],x[GUIDE_ITEMS],rows;
	const struct guide_item *items[GUIDE_ITEMS];
	int n=guide_items(context,widths,caps,items);
	guide_wrap(width,n,widths,row,x,&rows);
	return HOME_GUIDE_STRIP_HEIGHT+HOME_GUIDE_ROW_PITCH*(rows-1);
}

void home_guide_draw(cairo_t *cr,int width,int context) {
	int widths[GUIDE_ITEMS],caps[GUIDE_ITEMS],row[GUIDE_ITEMS],x[GUIDE_ITEMS],rows;
	const struct guide_item *items[GUIDE_ITEMS];
	int n=guide_items(context,widths,caps,items);
	int strip=MIN(width,guide_wrap(width,n,widths,row,x,&rows));
	int height=HOME_GUIDE_STRIP_HEIGHT+HOME_GUIDE_ROW_PITCH*(rows-1);
	// Dark glass in the tag shape with a steel-cyan contour.
	map_tag_path(cr,.5,.5,strip-1,height-1,GUIDE_CUT);
	shell_ink(cr,shell.glass,.94);cairo_fill_preserve(cr);
	shell_ink(cr,shell.edge,.80);
	cairo_set_line_width(cr,1);cairo_stroke(cr);
	PangoLayout *glyph=guide_layout(cr,11,PANGO_WEIGHT_SEMIBOLD),*label=guide_layout(cr,12,PANGO_WEIGHT_NORMAL);
	const double inset=(HOME_GUIDE_STRIP_HEIGHT-GUIDE_CAP)*.5;
	for(int i=0;i<n;i++) {
		double cx=x[i]+.5,cy=inset+row[i]*HOME_GUIDE_ROW_PITCH+.5,mid=cy-.5+GUIDE_CAP*.5;
		cairo_save(cr);
		cairo_translate(cr,cx,cy);
		guide_key_face(cr,caps[i]-1,GUIDE_CAP-1,GUIDE_CAP_CUT,FALSE);
		cairo_restore(cr);
		int w,h;
		pango_layout_set_text(glyph,items[i]->key,-1);
		pango_layout_get_pixel_size(glyph,&w,&h);
		ink(cr,shell.metal_ink);
		cairo_move_to(cr,round(x[i]+(caps[i]-w)*.5),round(mid-h*.5));
		pango_cairo_show_layout(cr,glyph);
		pango_layout_set_text(label,items[i]->caption,-1);
		pango_layout_get_pixel_size(label,&w,&h);
		ink(cr,shell.text);
		cairo_move_to(cr,x[i]+caps[i]+GUIDE_CAPTION_GAP,round(mid-h*.5));
		pango_cairo_show_layout(cr,label);
	}
	g_object_unref(glyph);
	g_object_unref(label);
}
