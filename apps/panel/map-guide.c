//go:build linux && cgo && panel

#include "map-guide.h"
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
static void keycap(cairo_t *cr,double w,double h,double cut,gboolean active) {
	face(cr,w,h,cut,.5);
	ink(cr,active?0x245360:0x162934);
	cairo_fill_preserve(cr);
	ink(cr,active?0x93eaf1:0x425d69);
	cairo_set_line_width(cr,1);
	cairo_stroke(cr);
}
static void key(cairo_t *cr,PangoLayout *layout,int x,int y,int width,const char *text,gboolean active) {
	cairo_save(cr);cairo_translate(cr,x,y);
	keycap(cr,width,17,4,active);
	pango_layout_set_text(layout,text,-1);
	int w,h;pango_layout_get_pixel_size(layout,&w,&h);
	ink(cr,active?0xecffff:0xc0d3de);
	cairo_move_to(cr,(width-w)*.5,(17-h)*.5);
	pango_cairo_show_layout(cr,layout);
	cairo_restore(cr);
}
static void legend(cairo_t *cr,PangoLayout *layout,int x,int y,const char *label) {
	ink(cr,0xc0d3de);
	pango_layout_set_text(layout,label,-1);
	cairo_move_to(cr,x,y+2);
	pango_cairo_show_layout(cr,layout);
}

void slash_guide_draw(cairo_t *cr,int width) {
	const int span=165;
	if(width<span) return;
	PangoLayout *layout=pango_cairo_create_layout(cr);
	PangoFontDescription *font=shell_font_description(NULL,10,PANGO_WEIGHT_SEMIBOLD);
	pango_layout_set_font_description(layout,font);pango_font_description_free(font);
	int x=width-span;
	key(cr,layout,x,1,23,"↑",FALSE);
	key(cr,layout,x+27,1,23,"↓",FALSE);
	key(cr,layout,x+54,1,33,"Tab",FALSE);
	key(cr,layout,x+91,1,38,"Enter",FALSE);
	key(cr,layout,x+133,1,32,"Esc",FALSE);
	g_object_unref(layout);
}

// Mission Log: A/D change day; L, Q or Esc close.
void mission_log_guide_draw(cairo_t *cr,int width) {
	if(width<160) return;
	PangoLayout *layout=pango_cairo_create_layout(cr);
	PangoFontDescription *font=shell_font_description(NULL,10,PANGO_WEIGHT_SEMIBOLD);
	pango_layout_set_font_description(layout,font);pango_font_description_free(font);
	key(cr,layout,0,1,19,"A",FALSE);
	key(cr,layout,22,1,19,"D",FALSE);
	key(cr,layout,width-80,1,20,"L",FALSE);
	key(cr,layout,width-56,1,20,"Q",FALSE);
	key(cr,layout,width-32,1,32,"Esc",FALSE);
	g_object_unref(layout);
}

void notification_log_guide_draw(cairo_t *cr,int width) {
	if(width<180) return;
	PangoLayout *layout=pango_cairo_create_layout(cr);
	PangoFontDescription *font=shell_font_description(NULL,10,PANGO_WEIGHT_SEMIBOLD);
	pango_layout_set_font_description(layout,font);pango_font_description_free(font);
	const char *directions[]={"W","A","S","D"};
	for(int i=0;i<4;i++) key(cr,layout,i*22,1,19,directions[i],FALSE);
	int close_y=21;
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
		close_y=41;
	}
	key(cr,layout,width-80,close_y,20,"Q",FALSE);
	key(cr,layout,width-56,close_y,20,"N",FALSE);
	key(cr,layout,width-32,close_y,32,"Esc",FALSE);
	g_object_unref(layout);
}

static int home_guide_columns(int width) {
	return MAX(1,(width-2*HOME_GUIDE_INSET)/HOME_GUIDE_CELL_WIDTH);
}

int home_guide_height(int width,gboolean default_node) {
	int cols=home_guide_columns(width),items=home_guide_items(default_node);
	return 2*HOME_GUIDE_INSET+HOME_GUIDE_ROW_HEIGHT*((items+cols-1)/cols);
}

void home_guide_draw(cairo_t *cr,int width,gboolean default_node) {
	int height=home_guide_height(width,default_node);
	face(cr,width,height,8,.5);
	ink(cr,0x0e1c25);cairo_fill_preserve(cr);
	ink(cr,0x637f8c);cairo_set_line_width(cr,1);cairo_stroke(cr);
	face(cr,width,height,8,3.6);
	ink(cr,0x324e5b);cairo_stroke(cr);
	static const char *keys[]={"W","/",",","R","N","L","D"};
	PangoLayout *layout=pango_cairo_create_layout(cr);
	PangoFontDescription *font=shell_font_description(NULL,10,PANGO_WEIGHT_SEMIBOLD);
	pango_layout_set_font_description(layout,font);pango_font_description_free(font);
	int cols=home_guide_columns(width),i=0;
	for(int n=0;n<(int)G_N_ELEMENTS(keys);n++) {
		if(n==0 && !default_node) continue;
		int x=HOME_GUIDE_INSET+(i%cols)*HOME_GUIDE_CELL_WIDTH;
		int y=HOME_GUIDE_INSET+(i/cols)*HOME_GUIDE_ROW_HEIGHT+2;
		key(cr,layout,x+1,y,20,keys[n],FALSE);
		i++;
	}
	g_object_unref(layout);
}
