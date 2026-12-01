//go:build linux && cgo && panel

#include "map-wifi-detail.h"
#include "analog-button.h"
#include "shell-paint.h"
#include "shell-type.h"
#include "../../internal/shellpaint/paint.h"

#include <math.h>
#include <string.h>

enum { CARD_CORNER=10, CARD_WIDTH=292, CARD_MIN_WIDTH=248, PAD=16, GAP=10, BUTTON_H=36, SHOW_W=60 };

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

static gboolean open_spot(struct profile_rect card,struct profile_rect safe,const GArray *avoid) {
	if(!inside(card,safe)) return FALSE;
	for(guint i=0;i<avoid->len;i++)
		if(overlap(card,rect(g_array_index(avoid,struct map_devices_rect,i)))>0) return FALSE;
	return TRUE;
}

// Beside the beacon like the planet card: flip sides or go above or below,
// slide past a blocking marker, else cover the least content.
static struct profile_rect place(struct profile_rect safe,struct profile_rect beacon,
		const GArray *avoid,double height) {
	for(int width=CARD_WIDTH;width>=CARD_MIN_WIDTH;width-=22) {
		double w=MIN(width,safe.w),h=height;
		double x=CLAMP(beacon.x+(beacon.w-w)*.5,safe.x,safe.x+safe.w-w);
		double y=CLAMP(beacon.y+(beacon.h-h)*.5,safe.y,safe.y+safe.h-h);
		struct profile_rect sides[]={
			{beacon.x+beacon.w+GAP,y,w,h}, {beacon.x-GAP-w,y,w,h},
			{x,beacon.y+beacon.h+GAP,w,h}, {x,beacon.y-GAP-h,w,h}
		};
		for(guint side=0;side<G_N_ELEMENTS(sides);side++) {
			struct profile_rect card=sides[side];
			if(open_spot(card,safe,avoid)) return card;
			for(guint i=0;i<avoid->len;i++) {
				struct map_devices_rect block=g_array_index(avoid,struct map_devices_rect,i);
				for(int after=0;after<2;after++) {
					card=sides[side];
					if(side<2) card.y=after?block.y+block.height+GAP:block.y-GAP-h;
					else card.x=after?block.x+block.width+GAP:block.x-GAP-w;
					if(open_spot(card,safe,avoid)) return card;
				}
			}
		}
	}
	struct profile_rect card={safe.x,safe.y,MIN(safe.w,CARD_MIN_WIDTH),height},best=card;
	double best_score=G_MAXDOUBLE;
	for(double y=safe.y;;y=MIN(y+24,safe.y+safe.h-height)) {
		for(double x=safe.x;;x=MIN(x+24,safe.x+safe.w-card.w)) {
			card.x=x;card.y=y;
			double score=hypot(x+card.w*.5-beacon.x-beacon.w*.5,y+height*.5-beacon.y-beacon.h*.5)+
				4*overlap(card,beacon);
			for(guint i=0;i<avoid->len;i++) score+=overlap(card,rect(g_array_index(avoid,struct map_devices_rect,i)));
			if(score<best_score) {best_score=score;best=card;}
			if(x>=safe.x+safe.w-card.w) break;
		}
		if(y>=safe.y+safe.h-height) break;
	}
	return best;
}

gboolean wifi_detail_connecting(const struct wifi_network *n) {
	return n->stage==WIFI_STAGE_ASSOCIATING || n->stage==WIFI_STAGE_AUTHENTICATING || n->stage==WIFI_STAGE_ADDRESS;
}
static gboolean live(const struct wifi_network *n) {return n->connected && n->stage==WIFI_STAGE_CONNECTED;}

gboolean wifi_detail_enabled(const struct wifi_detail_layout *l,const struct wifi_network *n,enum wifi_control c) {
	if(c<=WIFI_NO_CONTROL || c>=WIFI_CONTROL_COUNT || l->controls[c].w<=0) return FALSE;
	switch(c) {
	case WIFI_PRIMARY: return wifi_detail_connecting(n) || (!n->busy && n->stage!=WIFI_STAGE_DISCONNECTING);
	case WIFI_FORGET: return !n->busy && !wifi_detail_connecting(n);
	case WIFI_REMOVE: return !n->busy;
	default: return TRUE;
	}
}

// Rows from the top of the card; the card grows for the connected details,
// the password field and an error.
static double rows(const struct wifi_network *n,const struct wifi_detail_state *st,double *field_y) {
	double y=94;
	if(live(n)) y+=42;
	*field_y=y+18;
	if(st->field_open) y+=58;
	if(n->error) y+=38;
	return y+4;
}

gboolean wifi_detail_layout(struct wifi_detail_layout *out,struct profile_rect safe,
		struct map_devices_rect beacon,const GArray *avoid,const struct wifi_network *n,const struct wifi_detail_state *st) {
	struct profile_rect previous=out->card;
	*out=(struct wifi_detail_layout){0};
	double field_y,buttons=rows(n,st,&field_y);
	gboolean portal=live(n) && wifi_connectivity()==WIFI_NET_PORTAL;
	// A third button may wrap to a second row on a narrow card.
	double need=PAD-2+102+4+(portal?90:0)+(n->saved?83:0);
	double h=buttons+BUTTON_H+13+(need>CARD_WIDTH-PAD+2?BUTTON_H+6:0);
	if(safe.w<CARD_MIN_WIDTH || safe.h<h) return FALSE;
	struct profile_rect card=previous.h==h && open_spot(previous,safe,avoid)?previous:place(safe,rect(beacon),avoid,h);
	out->card=card;
	out->controls[WIFI_CLOSE]=(struct profile_rect){card.x+card.w-42,card.y+9,34,34};
	if(st->field_open) {
		out->controls[WIFI_FIELD]=(struct profile_rect){card.x+PAD,card.y+field_y,card.w-2*PAD-SHOW_W-6,32};
		out->controls[WIFI_SHOW]=(struct profile_rect){card.x+card.w-PAD-SHOW_W,card.y+field_y,SHOW_W,32};
	}
	const struct { enum wifi_control c;double w;gboolean on; } buttons_row[]={
		{WIFI_PRIMARY,102,TRUE},{WIFI_PORTAL,86,portal},{WIFI_FORGET,83,n->saved}
	};
	double x=card.x+PAD-2,y=card.y+buttons;
	for(guint i=0;i<G_N_ELEMENTS(buttons_row);i++) {
		if(!buttons_row[i].on) continue;
		if(x>card.x+PAD && x+buttons_row[i].w>card.x+card.w-PAD+2) {x=card.x+PAD-2;y+=BUTTON_H+6;}
		out->controls[buttons_row[i].c]=(struct profile_rect){x,y,buttons_row[i].w,BUTTON_H};
		x+=buttons_row[i].w+4;
	}
	if(st->confirming) {
		double w=MIN(320,safe.w);
		struct profile_rect box={safe.x+(safe.w-w)*.5,safe.y+(safe.h-150)*.5,w,150};
		out->confirmation=box;
		out->scrim=safe;
		out->controls[WIFI_CANCEL]=(struct profile_rect){box.x+PAD-2,box.y+101,72,36};
		out->controls[WIFI_REMOVE]=(struct profile_rect){box.x+PAD+74,box.y+101,130,36};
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

static PangoLayout *text(cairo_t *cr,const char *s,int width,int size,gboolean heading,int lines,PangoAlignment align) {
	PangoLayout *layout=pango_cairo_create_layout(cr);
	g_autoptr(PangoFontDescription) font=shell_font_description(heading?shell_display_font:NULL,size,PANGO_WEIGHT_NORMAL);
	pango_layout_set_font_description(layout,font);
	pango_layout_set_text(layout,s,-1);
	if(width>0) pango_layout_set_width(layout,width*PANGO_SCALE);
	pango_layout_set_height(layout,-lines);
	pango_layout_set_wrap(layout,PANGO_WRAP_WORD_CHAR);
	if(width>0) pango_layout_set_ellipsize(layout,PANGO_ELLIPSIZE_END);
	pango_layout_set_alignment(layout,align);
	return layout;
}
static void label(cairo_t *cr,const char *s,double x,double y,int width,int size,
		gboolean heading,int lines,PangoAlignment align,unsigned color) {
	g_autoptr(PangoLayout) layout=text(cr,s,width,size,heading,lines,align);
	cairo_move_to(cr,x,y);ink(cr,color);pango_cairo_show_layout(cr,layout);
}

static void action(cairo_t *cr,struct profile_rect r,const char *title,unsigned color,GtkStateFlags flags) {
	if(r.w<=0) return;
	analog_button_paint(cr,r.x,r.y,r.w,r.h,flags);
	label(cr,title,r.x,r.y+9,r.w,14,FALSE,1,PANGO_ALIGN_CENTER,
		flags&GTK_STATE_FLAG_INSENSITIVE?shell_mix(shell.header_ink,shell.glass,.45):color);
}

static GtkStateFlags button_state(const struct wifi_detail_layout *l,const struct wifi_network *n,
		enum wifi_control c,enum wifi_control focused,enum wifi_control pressed) {
	return (c==focused?GTK_STATE_FLAG_FOCUS_VISIBLE:0)|(c==pressed?GTK_STATE_FLAG_ACTIVE:0)|
		(wifi_detail_enabled(l,n,c)?0:GTK_STATE_FLAG_INSENSITIVE);
}

static cairo_t *card_surface(GtkSnapshot *snap,struct profile_rect r) {
	return gtk_snapshot_append_cairo(snap,&GRAPHENE_RECT_INIT(floor(r.x),floor(r.y),ceil(r.w)+1,ceil(r.h)+1));
}

static char *rate_text(double bytes) {
	double kb=bytes/1000;
	if(kb>=1000) return g_strdup_printf("%.1f MB/s",kb/1000);
	return g_strdup_printf(kb<1?"%.1f KB/s":"%.0f KB/s",kb);
}

// The password field takes typed text from the HUD's keys, so W, A, S and D
// are text here. The end of a long entry stays in view.
static void field(cairo_t *cr,struct profile_rect r,const char *password,gboolean reveal,gboolean focused) {
	cairo_rectangle(cr,r.x+.5,r.y+.5,r.w-1,r.h-1);
	ink(cr,shell.well);cairo_fill_preserve(cr);
	ink(cr,focused?shell.focus:shell_mix(shell.edge,shell.glass,.55));cairo_set_line_width(cr,1);cairo_stroke(cr);
	GString *shown=g_string_new(NULL);
	if(reveal) g_string_append(shown,password);
	else for(glong i=g_utf8_strlen(password,-1);i>0;i--) g_string_append(shown,"•");
	g_autoptr(PangoLayout) layout=text(cr,shown->str,0,14,FALSE,1,PANGO_ALIGN_LEFT);
	g_string_free(shown,TRUE);
	int w,h;pango_layout_get_pixel_size(layout,&w,&h);
	double inner=r.w-18,x=r.x+8-MAX(0,w+2-inner);
	cairo_save(cr);
	cairo_rectangle(cr,r.x+2,r.y+2,r.w-4,r.h-4);cairo_clip(cr);
	cairo_move_to(cr,x,r.y+(r.h-h)*.5);ink(cr,shell.text);pango_cairo_show_layout(cr,layout);
	if(focused) {
		cairo_move_to(cr,round(x+w+1)+.5,r.y+8);cairo_line_to(cr,round(x+w+1)+.5,r.y+r.h-8);
		ink(cr,shell.text);cairo_stroke(cr);
	}
	cairo_restore(cr);
}

void wifi_detail_snapshot(GtkSnapshot *snap,const struct wifi_detail_layout *layout,const struct wifi_network *n,
		const struct wifi_detail_state *st,enum wifi_control focused,enum wifi_control pressed) {
	struct profile_rect r=layout->card;
	if(r.w<=0) return;
	cairo_t *cr=card_surface(snap,r);
	contour(cr,r);
	double x=r.x+PAD,field_y,buttons=rows(n,st,&field_y);
	label(cr,n->ssid,x,r.y+13,r.w-PAD-46,18,TRUE,1,PANGO_ALIGN_LEFT,shell.text);
	g_autofree char *aps=n->ap_count>1?g_strdup_printf(" · %d access points",n->ap_count):g_strdup("");
	g_autofree char *kind=g_strdup_printf("%s · %g GHz · channel %d%s",
		n->security==WIFI_OPEN?"Open network":n->security_label,n->band,n->channel,aps);
	label(cr,kind,x,r.y+40,r.w-2*PAD,13,FALSE,1,PANGO_ALIGN_LEFT,shell_mix(shell.header_ink,shell.glass,.2));
	enum wifi_connectivity net=wifi_connectivity();
	gboolean warn=live(n) && (net==WIFI_NET_PORTAL || net==WIFI_NET_NONE || net==WIFI_NET_LIMITED);
	label(cr,n->status,x,r.y+68,r.w-2*PAD-80,14,FALSE,1,PANGO_ALIGN_LEFT,
		warn?shell.warn:live(n)?shell_mix(shell.focus,shell.text,.25):shell_mix(shell.header_ink,shell.glass,.12));
	g_autofree char *signal=g_strdup_printf("Signal %d%%",n->strength);
	label(cr,signal,x,r.y+68,r.w-2*PAD,14,FALSE,1,PANGO_ALIGN_RIGHT,shell.header_ink);
	double y=r.y+94;
	if(live(n)) {
		const char *address=wifi_address();
		label(cr,"Address",x,y,70,13,FALSE,1,PANGO_ALIGN_LEFT,shell_mix(shell.header_ink,shell.glass,.3));
		label(cr,address?address:"—",x+66,y,r.w-2*PAD-66,13,FALSE,1,PANGO_ALIGN_LEFT,shell.text);
		label(cr,"Traffic",x,y+19,70,13,FALSE,1,PANGO_ALIGN_LEFT,shell_mix(shell.header_ink,shell.glass,.3));
		g_autofree char *down=st->rx>=0?rate_text(st->rx):NULL,*up=st->tx>=0?rate_text(st->tx):NULL;
		g_autofree char *traffic=down?g_strdup_printf("↓ %s · ↑ %s",down,up):g_strdup("—");
		label(cr,traffic,x+66,y+19,r.w-2*PAD-66,13,FALSE,1,PANGO_ALIGN_LEFT,shell.text);
	}
	if(st->field_open) {
		label(cr,"Password",x,r.y+field_y-18,r.w-2*PAD,12,FALSE,1,PANGO_ALIGN_LEFT,shell_mix(shell.header_ink,shell.glass,.2));
		field(cr,layout->controls[WIFI_FIELD],st->password?st->password:"",st->reveal,focused==WIFI_FIELD);
		action(cr,layout->controls[WIFI_SHOW],st->reveal?"Hide":"Show",shell.text,
			button_state(layout,n,WIFI_SHOW,focused,pressed));
	}
	if(n->error) label(cr,n->error,x,r.y+buttons-38,r.w-2*PAD,13,FALSE,2,PANGO_ALIGN_LEFT,shell.warn);
	action(cr,layout->controls[WIFI_CLOSE],"×",shell.text,button_state(layout,n,WIFI_CLOSE,focused,pressed));
	const char *primary=wifi_detail_connecting(n)?"Cancel":n->connected?"Disconnect":"Connect";
	action(cr,layout->controls[WIFI_PRIMARY],primary,shell_mix(shell.focus,shell.text,.5),
		button_state(layout,n,WIFI_PRIMARY,focused,pressed)|GTK_STATE_FLAG_CHECKED);
	action(cr,layout->controls[WIFI_PORTAL],"Sign in…",shell.warn,button_state(layout,n,WIFI_PORTAL,focused,pressed));
	action(cr,layout->controls[WIFI_FORGET],"Forget…",shell_mix(shell.warn,shell.text,.2),button_state(layout,n,WIFI_FORGET,focused,pressed));
	cairo_destroy(cr);

	r=layout->confirmation;
	if(r.w<=0) return;
	struct profile_rect shade=layout->scrim;
	const GdkRGBA dim=shell_rgba(shell.well,.55);
	gtk_snapshot_append_color(snap,&dim,
		&GRAPHENE_RECT_INIT(shade.x,shade.y,shade.w,shade.h));
	cr=card_surface(snap,r);
	contour(cr,r);
	g_autofree char *question=g_strdup_printf("Forget %s?",n->ssid);
	g_autoptr(PangoLayout) title=text(cr,question,r.w-2*PAD,18,TRUE,2,PANGO_ALIGN_LEFT);
	int title_h;pango_layout_get_pixel_size(title,NULL,&title_h);
	cairo_move_to(cr,r.x+PAD,r.y+14);ink(cr,shell.text);pango_cairo_show_layout(cr,title);
	label(cr,"Mothership forgets the saved password. You’ll need to enter it again to connect.",
		r.x+PAD,r.y+18+title_h,r.w-2*PAD,13,FALSE,2,PANGO_ALIGN_LEFT,shell_mix(shell.header_ink,shell.glass,.2));
	action(cr,layout->controls[WIFI_CANCEL],"Cancel",shell.text,button_state(layout,n,WIFI_CANCEL,focused,pressed));
	action(cr,layout->controls[WIFI_REMOVE],"Forget network",shell_mix(shell.warn,shell.text,.2),button_state(layout,n,WIFI_REMOVE,focused,pressed));
	cairo_destroy(cr);
}
