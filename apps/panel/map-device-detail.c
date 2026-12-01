//go:build linux && cgo && panel

#include "map-device-detail.h"
#include "analog-button.h"
#include "shell-paint.h"
#include "shell-type.h"
#include "../../internal/shellpaint/paint.h"
#include "systems-board.h"

#include <math.h>

enum { CARD_CORNER=10, CARD_WIDTH=282, CARD_MIN_WIDTH=224, CARD_HEIGHT=150, PAD=16, GAP=10 };

static struct profile_rect rect(struct map_devices_rect r) {
	return (struct profile_rect){r.x,r.y,r.width,r.height};
}

static double overlap(struct profile_rect a,struct profile_rect b) {
	double w=MIN(a.x+a.w+GAP,b.x+b.w)-MAX(a.x-GAP,b.x);
	double h=MIN(a.y+a.h+GAP,b.y+b.h)-MAX(a.y-GAP,b.y);
	return MAX(0,w)*MAX(0,h);
}

static gboolean inside(struct profile_rect a,struct profile_rect b) {
	return a.x>=b.x && a.y>=b.y && a.x+a.w<=b.x+b.w && a.y+a.h<=b.y+b.h;
}

static gboolean near_planet(struct profile_rect card,struct profile_rect planet) {
	// Keep the gap local along both axes, including when the card slides.
	const double reach=GAP+1e-6;
	return card.x<=planet.x+planet.w+reach && card.x+card.w>=planet.x-reach &&
		card.y<=planet.y+planet.h+reach && card.y+card.h>=planet.y-reach;
}

static gboolean open_spot(struct profile_rect card,struct profile_rect safe,const GArray *avoid) {
	if(!inside(card,safe)) return FALSE;
	for(guint i=0;i<avoid->len;i++)
		if(overlap(card,rect(g_array_index(avoid,struct map_devices_rect,i)))>0) return FALSE;
	return TRUE;
}

static struct profile_rect place(struct profile_rect safe,struct profile_rect planet,
		const GArray *avoid,double height) {
	for(int width=CARD_WIDTH;width>=CARD_MIN_WIDTH;width-=29) {
		double w=MIN(width,safe.w),h=height;
		double x=CLAMP(planet.x+(planet.w-w)*.5,safe.x,safe.x+safe.w-w);
		double y=CLAMP(planet.y+(planet.h-h)*.5,safe.y,safe.y+safe.h-h);
		struct profile_rect sides[]={
			{planet.x+planet.w+GAP,y,w,h}, {planet.x-GAP-w,y,w,h},
			{x,planet.y+planet.h+GAP,w,h}, {x,planet.y-GAP-h,w,h}
		};
		for(guint side=0;side<G_N_ELEMENTS(sides);side++)
			if(open_spot(sides[side],safe,avoid)) return sides[side];
		for(guint side=0;side<G_N_ELEMENTS(sides);side++) {
			// Slide along the planet's side past an occupied marker or board.
			for(guint i=0;i<avoid->len;i++) {
				struct map_devices_rect block=g_array_index(avoid,struct map_devices_rect,i);
				for(int after=0;after<2;after++) {
					struct profile_rect card=sides[side];
					if(side<2) card.y=after?block.y+block.height+GAP:block.y-GAP-h;
					else card.x=after?block.x+block.width+GAP:block.x-GAP-w;
					if(near_planet(card,planet) && open_spot(card,safe,avoid)) return card;
				}
			}
		}
	}
	// Search only beside the planet in a crowded frame. First keep the
	// selected planet visible, then minimize overlap with other content.
	struct profile_rect card={0,0,CARD_MIN_WIDTH,height},best=card;
	double max_x=safe.x+safe.w-card.w,max_y=safe.y+safe.h-height;
	double left=CLAMP(planet.x-card.w-GAP,safe.x,max_x);
	double right=CLAMP(planet.x+planet.w+GAP,safe.x,max_x);
	double top=CLAMP(planet.y-height-GAP,safe.y,max_y);
	double bottom=CLAMP(planet.y+planet.h+GAP,safe.y,max_y);
	double best_cover=G_MAXDOUBLE,best_score=G_MAXDOUBLE;
	for(double y=top;;y=MIN(y+24,bottom)) {
		for(double x=left;;x=MIN(x+24,right)) {
			card.x=x;card.y=y;
			double cover=overlap(card,planet);
			double score=hypot(x+card.w*.5-planet.x-planet.w*.5,y+height*.5-planet.y-planet.h*.5);
			for(guint i=0;i<avoid->len;i++) score+=overlap(card,rect(g_array_index(avoid,struct map_devices_rect,i)));
			if(cover<best_cover || (cover==best_cover && score<best_score)) {
				best_cover=cover;best_score=score;best=card;
			}
			if(x>=right) break;
		}
		if(y>=bottom) break;
	}
	return best;
}

gboolean device_detail_layout(struct device_detail_layout *out,struct profile_rect safe,
		struct map_devices_rect planet,const GArray *avoid,const struct bt_device *d,gboolean confirming) {
	struct profile_rect previous=out->card;
	*out=(struct device_detail_layout){0};
	double h=CARD_HEIGHT+(d->error?35:0);
	if(safe.w<CARD_MIN_WIDTH || safe.h<h) return FALSE;
	struct profile_rect anchor=rect(planet);
	struct profile_rect card=previous.h==h && near_planet(previous,anchor) && open_spot(previous,safe,avoid)
		?previous:place(safe,anchor,avoid,h);
	out->card=card;
	out->controls[DEVICE_CLOSE]=(struct profile_rect){card.x+card.w-42,card.y+9,34,34};
	out->controls[DEVICE_CONNECTION]=(struct profile_rect){card.x+PAD-2,card.y+101,102,36};
	out->controls[DEVICE_FORGET]=(struct profile_rect){card.x+PAD+104,card.y+101,83,36};
	if(confirming) {
		double w=MIN(310,safe.w);
		struct profile_rect box={safe.x+(safe.w-w)*.5,safe.y+(safe.h-150)*.5,w,150};
		out->confirmation=box;
		out->scrim=safe;
		out->controls[DEVICE_CANCEL]=(struct profile_rect){box.x+PAD-2,box.y+101,72,36};
		out->controls[DEVICE_REMOVE]=(struct profile_rect){box.x+PAD+74,box.y+101,120,36};
	}
	return TRUE;
}

static void ink(cairo_t *cr,unsigned rgb) {
	cairo_set_source_rgb(cr,(rgb>>16)/255.,(rgb>>8&255)/255.,(rgb&255)/255.);
}

static void contour(cairo_t *cr,struct profile_rect r) {
	const double x=r.x+.5,y=r.y+.5,w=r.w-1,h=r.h-1,c=CARD_CORNER;
	cairo_move_to(cr,x+c,y);cairo_line_to(cr,x+w-c,y);
	cairo_line_to(cr,x+w,y+c);cairo_line_to(cr,x+w,y+h-c);
	cairo_line_to(cr,x+w-c,y+h);cairo_line_to(cr,x+c,y+h);
	cairo_line_to(cr,x,y+h-c);cairo_line_to(cr,x,y+c);
	cairo_close_path(cr);
	ink(cr,shell.glass);cairo_fill_preserve(cr);
	ink(cr,shell_mix(shell.edge,shell.glass,.15));cairo_set_line_width(cr,1);cairo_stroke(cr);
}

static int label(cairo_t *cr,const char *text,double x,double y,int width,int size,
		gboolean heading,int lines,PangoAlignment align,unsigned color) {
	g_autoptr(PangoLayout) layout=pango_cairo_create_layout(cr);
	g_autoptr(PangoFontDescription) font=shell_font_description(heading?shell_display_font:NULL,size,PANGO_WEIGHT_NORMAL);
	pango_layout_set_font_description(layout,font);
	pango_layout_set_text(layout,text,-1);
	pango_layout_set_width(layout,width*PANGO_SCALE);
	pango_layout_set_height(layout,-lines);
	pango_layout_set_wrap(layout,PANGO_WRAP_WORD_CHAR);
	pango_layout_set_ellipsize(layout,PANGO_ELLIPSIZE_END);
	pango_layout_set_alignment(layout,align);
	int height;
	pango_layout_get_pixel_size(layout,NULL,&height);
	cairo_move_to(cr,x,y);ink(cr,color);pango_cairo_show_layout(cr,layout);
	return height;
}

static const char *kind(const char *icon) {
	const char *glyph=systems_bt_glyph(icon);
	const char *glyphs[]={"headphones","speaker-box","mouse","keyboard","phone","monitor"};
	const char *names[]={"Headphones","Speaker","Mouse","Keyboard","Phone","Display"};
	for(guint i=0;i<G_N_ELEMENTS(glyphs);i++)
		if(g_str_equal(glyph,glyphs[i])) return names[i];
	return "Bluetooth device";
}

static void action(cairo_t *cr,struct profile_rect r,const char *title,unsigned color,GtkStateFlags flags) {
	analog_button_paint(cr,r.x,r.y,r.w,r.h,flags);
	label(cr,title,r.x,r.y+9,r.w,14,FALSE,1,PANGO_ALIGN_CENTER,
		flags&GTK_STATE_FLAG_INSENSITIVE?shell_mix(shell.header_ink,shell.glass,.45):color);
}

static GtkStateFlags button_state(enum device_control control,enum device_control focused,enum device_control pressed) {
	return (control==focused?GTK_STATE_FLAG_FOCUS_VISIBLE:0)|(control==pressed?GTK_STATE_FLAG_ACTIVE:0);
}

static cairo_t *card_surface(GtkSnapshot *snap,struct profile_rect r) {
	return gtk_snapshot_append_cairo(snap,&GRAPHENE_RECT_INIT(floor(r.x),floor(r.y),ceil(r.w)+1,ceil(r.h)+1));
}

void device_detail_snapshot(GtkSnapshot *snap,const struct device_detail_layout *layout,const struct bt_device *d,
		enum device_control focused,enum device_control pressed) {
	struct profile_rect r=layout->card;
	if(r.w<=0) return;
	cairo_t *cr=card_surface(snap,r);
	contour(cr,r);
	double x=r.x+PAD,y=r.y+13;
	int name_h=label(cr,d->name,x,y,r.w-PAD-46,18,TRUE,2,PANGO_ALIGN_LEFT,shell.text);
	label(cr,kind(d->icon),x,y+name_h+2,r.w-2*PAD,13,FALSE,1,PANGO_ALIGN_LEFT,shell_mix(shell.header_ink,shell.glass,.2));
	const char *status=d->busy?d->status:d->connected?"Connected":"Not connected";
	label(cr,status,x,r.y+77,r.w-2*PAD,14,FALSE,1,PANGO_ALIGN_LEFT,d->connected && !d->busy?shell_mix(shell.focus,shell.text,.25):shell_mix(shell.header_ink,shell.glass,.12));
	if(d->battery>=0) {
		g_autofree char *battery=g_strdup_printf("Battery %d%%",d->battery);
		label(cr,battery,x,r.y+77,r.w-2*PAD,14,FALSE,1,PANGO_ALIGN_RIGHT,d->battery<=20?shell.warn:shell.header_ink);
	}
	if(d->error) label(cr,d->error,x,r.y+137,r.w-2*PAD,13,FALSE,2,PANGO_ALIGN_LEFT,shell.warn);
	GtkStateFlags off=d->busy?GTK_STATE_FLAG_INSENSITIVE:0;
	action(cr,layout->controls[DEVICE_CLOSE],"×",shell.text,button_state(DEVICE_CLOSE,focused,pressed));
	action(cr,layout->controls[DEVICE_CONNECTION],d->connected?"Disconnect":"Connect",shell_mix(shell.focus,shell.text,.5),
		button_state(DEVICE_CONNECTION,focused,pressed)|GTK_STATE_FLAG_CHECKED|off);
	action(cr,layout->controls[DEVICE_FORGET],"Forget…",shell_mix(shell.warn,shell.text,.2),button_state(DEVICE_FORGET,focused,pressed)|off);
	cairo_destroy(cr);

	r=layout->confirmation;
	if(r.w<=0) return;
	struct profile_rect shade=layout->scrim;
	const GdkRGBA dim=shell_rgba(shell.well,.55);
	gtk_snapshot_append_color(snap,&dim,
		&GRAPHENE_RECT_INIT(shade.x,shade.y,shade.w,shade.h));
	cr=card_surface(snap,r);
	contour(cr,r);
	g_autofree char *question=g_strdup_printf("Forget %s?",d->name);
	int title_h=label(cr,question,r.x+PAD,r.y+14,r.w-2*PAD,18,TRUE,2,PANGO_ALIGN_LEFT,shell.text);
	label(cr,"You’ll need to pair this device again before you can connect.",
		r.x+PAD,r.y+18+title_h,r.w-2*PAD,13,FALSE,2,PANGO_ALIGN_LEFT,shell_mix(shell.header_ink,shell.glass,.2));
	action(cr,layout->controls[DEVICE_CANCEL],"Cancel",shell.text,button_state(DEVICE_CANCEL,focused,pressed));
	action(cr,layout->controls[DEVICE_REMOVE],"Forget device",shell_mix(shell.warn,shell.text,.2),button_state(DEVICE_REMOVE,focused,pressed)|off);
	cairo_destroy(cr);
}

void device_detail_focus(GtkSnapshot *snap,struct map_devices_rect box) {
	if(box.width<=0) return;
	const double x=box.x,y=box.y,w=box.width,h=box.height;
	cairo_t *cr=gtk_snapshot_append_cairo(snap,&GRAPHENE_RECT_INIT(x-1,y-1,w+2,h+2));
	for(int i=0;i<4;i++) {
		int xx=i%2,yy=i/2,sx=xx?-1:1,sy=yy?-1:1;
		cairo_move_to(cr,x+xx*w+sx*6,y+yy*h);
		cairo_line_to(cr,x+xx*w,y+yy*h+sy*6);
	}
	ink(cr,shell.focus);cairo_set_line_width(cr,1.2);cairo_stroke(cr);
	cairo_destroy(cr);
}
