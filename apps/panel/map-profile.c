//go:build linux && cgo && panel

#include "../../internal/shellpaint/paint.h"
#include "map-profile.h"
#include "map_hud.h"
#include "analog-button.h"
#include "shell-type.h"
#include <gio/gdesktopappinfo.h>
#include <math.h>
#include <string.h>

static void cutout(cairo_t *cr,struct profile_rect r,double c) {
	double x=r.x,y=r.y,w=r.w,h=r.h;
	cairo_move_to(cr,x+c,y);
	cairo_line_to(cr,x+w-c,y);
	cairo_line_to(cr,x+w,y+c);
	cairo_line_to(cr,x+w,y+h-c);
	cairo_line_to(cr,x+w-c,y+h);
	cairo_line_to(cr,x+c,y+h);
	cairo_line_to(cr,x,y+h-c);
	cairo_line_to(cr,x,y+c);
	cairo_close_path(cr);
}

// The parallel outer polygon comes from a perpendicular offset of the
// inner edges. A 45-degree cut therefore changes by g*(2-sqrt(2)).
static void rim(cairo_t *cr,struct profile_rect inner) {
	const double g=PROFILE_RIM_GAP,c=PROFILE_CORNER+g*(2-G_SQRT2);
	const double x=inner.x-g,y=inner.y-g,w=inner.w+2*g,h=inner.h+2*g;
	const double p[8][2]={{x+c,y},{x+w-c,y},{x+w,y+c},{x+w,y+h-c},
		{x+w-c,y+h},{x+c,y+h},{x,y+h-c},{x,y+c}};
	const double leg=7, dash[]={5,5};
	cairo_set_line_width(cr,1.15);
	shell_ink(cr,shell_mix(shell.focus,shell.edge,.25),.85);
	// Join every diagonal and its straight corner runs as one contour.
	cairo_new_path(cr);
	for(int i=0;i<8;i+=2) {
		const double *a=p[(i+6)%8], *b=p[(i+7)%8],*d=p[i],*e=p[(i+1)%8];
		double n=hypot(a[0]-b[0],a[1]-b[1]),m=hypot(e[0]-d[0],e[1]-d[1]);
		cairo_move_to(cr,b[0]+(a[0]-b[0])*leg/n,b[1]+(a[1]-b[1])*leg/n);
		cairo_line_to(cr,b[0],b[1]);cairo_line_to(cr,d[0],d[1]);
		cairo_line_to(cr,d[0]+(e[0]-d[0])*leg/m,d[1]+(e[1]-d[1])*leg/m);
	}
	cairo_stroke(cr);
	shell_ink(cr,shell_mix(shell.focus,shell.edge,.25),.56);
	cairo_set_dash(cr,dash,2,0);
	for(int i=0;i<8;i+=2) {
		const double *a=p[i],*b=p[i+1];
		double n=hypot(b[0]-a[0],b[1]-a[1]);
		if(n<2*(leg+4)) continue;
		double dx=(b[0]-a[0])*(leg+4)/n,dy=(b[1]-a[1])*(leg+4)/n;
		cairo_move_to(cr,a[0]+dx,a[1]+dy);cairo_line_to(cr,b[0]-dx,b[1]-dy);
	}
	cairo_stroke(cr);
	cairo_set_dash(cr,NULL,0,0);
}

static void print_label(cairo_t *cr,const char *value,double x,double y,double w,double size,gboolean strong,unsigned color) {
	PangoLayout *layout=pango_cairo_create_layout(cr);
	PangoFontDescription *font=shell_font_description(strong?shell_display_font:NULL,size,
		strong?PANGO_WEIGHT_NORMAL:PANGO_WEIGHT_MEDIUM);
	pango_layout_set_font_description(layout,font);
	pango_layout_set_text(layout,value,-1);
	pango_layout_set_single_paragraph_mode(layout,TRUE);
	pango_layout_set_width(layout,w*PANGO_SCALE);
	if (strong) {
		// Detail must identify ships whose Home labels share a shortened prefix.
		pango_layout_set_wrap(layout,PANGO_WRAP_CHAR);
		int height;
		pango_layout_get_pixel_size(layout,NULL,&height);
		while (height>34 && size>10) {
			pango_font_description_set_absolute_size(font,--size*PANGO_SCALE);
			pango_layout_set_font_description(layout,font);
			pango_layout_get_pixel_size(layout,NULL,&height);
		}
	} else {
		pango_layout_set_ellipsize(layout,PANGO_ELLIPSIZE_END);
	}
	cairo_move_to(cr,x,y);
	shell_ink(cr,color,1);
	pango_cairo_show_layout(cr,layout);
	pango_font_description_free(font);
	g_object_unref(layout);
}

static void label(cairo_t *cr,const char *value,double x,double y,double w,double size,gboolean strong) {
	print_label(cr,value,x,y,w,size,strong,strong?shell.text:shell.accent);
}

// Engraved capitals on the card's plate, centred on mid. A light copy one pixel
// lower reads as the cut's lit edge.
static void caps_label(cairo_t *cr,const char *value,double x,double mid,double size,double spacing,gboolean right) {
	PangoLayout *layout=pango_cairo_create_layout(cr);
	PangoFontDescription *font=shell_font_description(NULL,size,PANGO_WEIGHT_SEMIBOLD);
	pango_layout_set_font_description(layout,font);
	pango_font_description_free(font);
	PangoAttrList *attrs=pango_attr_list_new();
	pango_attr_list_insert(attrs,pango_attr_letter_spacing_new((int)(spacing*PANGO_SCALE)));
	pango_layout_set_attributes(layout,attrs);
	pango_attr_list_unref(attrs);
	pango_layout_set_text(layout,value,-1);
	int w,h;
	pango_layout_get_pixel_size(layout,&w,&h);
	if(right) x-=w-spacing;
	cairo_set_source_rgba(cr,1,1,1,.6);
	cairo_move_to(cr,x,mid-h*.5+1);
	pango_cairo_show_layout(cr,layout);
	shell_ink(cr,shell.metal_ink,1);
	cairo_move_to(cr,x,mid-h*.5);
	pango_cairo_show_layout(cr,layout);
	g_object_unref(layout);
}

// A six-armed snowflake: the Cryosleep mark.
void profile_snowflake(cairo_t *cr,double cx,double cy,double r,unsigned ink,double alpha) {
	cairo_save(cr);
	cairo_translate(cr,cx,cy);
	shell_ink(cr,ink,alpha);
	cairo_set_line_width(cr,MAX(1,r*.16));
	cairo_set_line_cap(cr,CAIRO_LINE_CAP_ROUND);
	for(int i=0;i<3;i++) {
		cairo_move_to(cr,0,-r);cairo_line_to(cr,0,r);
		// Branch tips only where they stay apart.
		for(int end=-1;r>=6 && end<=1;end+=2) {
			cairo_move_to(cr,-r*.3,end*r*.72);cairo_line_to(cr,0,end*r*.45);cairo_line_to(cr,r*.3,end*r*.72);
		}
		cairo_rotate(cr,G_PI/3);
	}
	cairo_stroke(cr);
	cairo_restore(cr);
}

static unsigned key_state(GtkStateFlags s) {
	return (s&GTK_STATE_FLAG_INSENSITIVE?SHELL_KEY_OFF:0)|(s&GTK_STATE_FLAG_PRELIGHT?SHELL_KEY_HOVER:0)|
		(s&GTK_STATE_FLAG_ACTIVE?SHELL_KEY_DOWN:0)|(s&GTK_STATE_FLAG_CHECKED?SHELL_KEY_ON:0)|
		(s&GTK_STATE_FLAG_FOCUS_VISIBLE?SHELL_KEY_FOCUS:0);
}

void profile_data_free(gpointer p) {
	struct profile_data *d=p;
	g_free(d->description);
	g_strfreev(d->app_ids);
	g_clear_pointer(&d->icons,g_ptr_array_unref);
	g_clear_pointer(&d->paint,gsk_render_node_unref);
	g_free(d);
}

GHashTable *profile_parse(const char *rows) {
	GHashTable *out=g_hash_table_new_full(g_str_hash,g_str_equal,g_free,profile_data_free);
	g_auto(GStrv) lines=g_strsplit(rows,"\n",-1);
	for(char **line=lines; *line; ++line) {
		g_auto(GStrv) fields=g_strsplit(*line,"\t",11);
		int count=g_strv_length(fields);
		if(count<6 || count>11) continue;
		struct profile_data *d=g_new0(struct profile_data,1);
		d->created_at=g_ascii_strtoll(fields[1],NULL,10);
		d->last_active=g_ascii_strtoll(fields[2],NULL,10);
		d->empty=g_str_equal(fields[3],"true");
		d->description=g_strdup(fields[4]);
		d->app_ids=g_strsplit(fields[5],",",-1);
		d->shortcut=count>=7?CLAMP((int)g_ascii_strtoll(fields[6],NULL,10),0,9):0;
		d->loadout=count>=8?CLAMP((int)g_ascii_strtoll(fields[7],NULL,10),0,8):0;
		d->today_closed=count>=10?MAX(0,g_ascii_strtoll(fields[8],NULL,10)):0;
		d->today_open=count>=10?MAX(0,g_ascii_strtoll(fields[9],NULL,10)):0;
		d->cryo=count==11?MAX(0,g_ascii_strtoll(fields[10],NULL,10)):0;
		g_hash_table_replace(out,g_strdup(fields[0]),d);
	}
	return out;
}

double profile_height(const struct profile_data *d) {
	return (shell.machined?143:108)+(d && *d->description?24:0)+(d && (d->created_at>0 || d->last_active>0)?22:0)+
		(d && (d->reactor || d->cryo)?22:0)+
		(d && d->loadout>0?22:0)+(d && (d->today_closed>0 || d->today_open>0)?22:0)+
		(d && d->empty?39:d && d->app_ids[0]?27:0);
}

static char *elapsed(gint64 from,gint64 now) {
	gint64 min=MAX((gint64)0,now-from)/60;
	if(min==0) return g_strdup("<1m");
	if(min<60) return g_strdup_printf("%" G_GINT64_FORMAT "m",min);
	if(min<1440) return g_strdup_printf("%" G_GINT64_FORMAT "h %" G_GINT64_FORMAT "m",min/60,min%60);
	return g_strdup_printf("%" G_GINT64_FORMAT "d %" G_GINT64_FORMAT "h",min/1440,(min%1440)/60);
}

static PangoLayout *stat_layout_ink(cairo_t *cr,const char *caption,const char *value,unsigned ink) {
	PangoLayout *layout=pango_cairo_create_layout(cr);
	PangoFontDescription *font=shell_font_description(NULL,12,PANGO_WEIGHT_MEDIUM);
	pango_layout_set_font_description(layout,font);
	pango_font_description_free(font);
	pango_layout_set_single_paragraph_mode(layout,TRUE);
	g_autofree char *line=g_markup_printf_escaped(
		"<span foreground=\"#%06x\">%s</span>  <span foreground=\"#%06x\" weight=\"semibold\">%s</span>",
		shell_mix(shell.header_ink,shell.edge,.5),caption,ink,value);
	pango_layout_set_markup(layout,line,-1);
	return layout;
}

static PangoLayout *stat_layout(cairo_t *cr,const char *caption,const char *value) {
	return stat_layout_ink(cr,caption,value,shell.text);
}

// Cryosleep · 42m asleep · 1.2 GiB held, in ice; it replaces the Reactor row.
static void cryo_row(cairo_t *cr,const struct profile_data *d,double x,double y,double w,gint64 now) {
	gint64 min=MAX((gint64)0,now-d->cryo)/60;
	g_autofree char *asleep=min<60?g_strdup_printf("%" G_GINT64_FORMAT "m asleep",min):
		g_strdup_printf("%" G_GINT64_FORMAT "h %" G_GINT64_FORMAT "m asleep",min/60,min%60);
	g_autofree char *value=d->reactor?g_strdup_printf("%s · %.1f GiB held",asleep,d->reactor_ram/10.):
		g_strdup_printf("%s · RAM held",asleep);
	// Both finishes draw the rows on a dark register, where ice reads.
	PangoLayout *row=stat_layout_ink(cr,"Cryosleep",value,shell.ice);
	int lh;pango_layout_get_pixel_size(row,NULL,&lh);
	profile_snowflake(cr,x+5,y+lh*.5,5,shell.ice,1);
	pango_layout_set_width(row,MAX(1,w-16)*PANGO_SCALE);
	pango_layout_set_ellipsize(row,PANGO_ELLIPSIZE_END);
	cairo_move_to(cr,x+16,y);
	pango_cairo_show_layout(cr,row);
	g_object_unref(row);
}

// Reactor · CPU n% · RAM x GiB: a level bar for the higher host share, amber
// while the fleet mark is hot (node-reactors.md#readings).
static void reactor_row(cairo_t *cr,const struct profile_data *d,double x,double y,double w) {
	g_autofree char *cpu=d->reactor_cpu>=0?g_strdup_printf("%d%%",d->reactor_cpu):g_strdup("—");
	g_autofree char *value=g_strdup_printf("CPU %s · RAM %.1f GiB",cpu,d->reactor_ram/10.);
	const unsigned hue=d->reactor_hot?shell.accent:shell.focus;
	PangoLayout *row=stat_layout_ink(cr,"Reactor",value,d->reactor_hot?shell.accent:shell.text);
	int lh;pango_layout_get_pixel_size(row,NULL,&lh);
	const double bx=x+3,by=y+lh*.5-5,level=10*CLAMP(d->reactor_level/100.,.1,1);
	shell_ink(cr,hue,.25);cairo_rectangle(cr,bx,by,3,10);cairo_fill(cr);
	shell_ink(cr,hue,.95);cairo_rectangle(cr,bx,by+10-level,3,level);cairo_fill(cr);
	pango_layout_set_width(row,MAX(1,w-16)*PANGO_SCALE);
	pango_layout_set_ellipsize(row,PANGO_ELLIPSIZE_END);
	cairo_move_to(cr,x+16,y);
	pango_cairo_show_layout(cr,row);
	g_object_unref(row);
}

static void stat_icon(cairo_t *cr,double x,double y,gboolean activity) {
	cairo_new_path(cr);
	shell_ink(cr,shell_mix(shell.edge,shell.text,.3),1);
	cairo_set_line_width(cr,1);
	cairo_set_line_join(cr,CAIRO_LINE_JOIN_ROUND);
	cairo_set_line_cap(cr,CAIRO_LINE_CAP_ROUND);
	if(!activity) {
		cairo_arc(cr,x+5,y,4.5,0,2*G_PI);
		cairo_move_to(cr,x+5,y-2.5);
		cairo_line_to(cr,x+5,y);
		cairo_line_to(cr,x+7,y+1.5);
	} else {
		cairo_move_to(cr,x,y);cairo_line_to(cr,x+3,y);
		cairo_line_to(cr,x+4.6,y-3.2);cairo_line_to(cr,x+6.1,y+3.1);
		cairo_line_to(cr,x+7.8,y-1.0);cairo_line_to(cr,x+9,y);
		cairo_line_to(cr,x+11,y);
	}
	cairo_stroke(cr);
}

static void profile_stats(cairo_t *cr,const struct profile_data *d,double x,double y,double w,gint64 now) {
	g_autofree char *age=d->created_at>0?elapsed(d->created_at,now):NULL;
	g_autofree char *idle=d->last_active>0?elapsed(d->last_active,now):NULL;
	g_autofree char *active=idle?g_strdup_printf("%s ago",idle):NULL;
	const char *values[]={age,active};
	const char *captions[]={"Running time","Last active"};
	PangoLayout *layouts[2]={NULL,NULL};
	int natural[2]={0,0};
	const double icon_gap=16,seam_gap=19;
	gboolean paired=age && active;
	double available=MAX(0,w-icon_gap*(paired?2:1)-(paired?seam_gap:0));
	for(int n=0;n<2;n++) if(values[n]) {
		layouts[n]=stat_layout(cr,captions[n],values[n]);
		pango_layout_get_pixel_size(layouts[n],&natural[n],NULL);
	}
	if(paired && natural[0]+natural[1]>available) {
		// At narrow windows keep both groups on the same row and prefer
		// both real values to squeezing each of the long captions.
		const char *compact[]={"Run","Active"};
		for(int n=0;n<2;n++) {
			g_object_unref(layouts[n]);
			layouts[n]=stat_layout(cr,compact[n],values[n]);
			pango_layout_get_pixel_size(layouts[n],&natural[n],NULL);
		}
	}
	double widths[2]={MIN(natural[0],available),MIN(natural[1],available)};
	if(paired && natural[0]+natural[1]>available) {
		widths[0]=MIN(natural[0],available-MIN(natural[1],available*.5));
		widths[1]=available-widths[0];
	}
	for(int n=0;n<2;n++) if(layouts[n]) {
		int h;pango_layout_get_pixel_size(layouts[n],NULL,&h);
		stat_icon(cr,x,y+h*.5,n==1);
		pango_layout_set_width(layouts[n],MAX(1,widths[n])*PANGO_SCALE);
		pango_layout_set_ellipsize(layouts[n],PANGO_ELLIPSIZE_END);
		cairo_move_to(cr,x+icon_gap,y);
		pango_cairo_show_layout(cr,layouts[n]);
		x+=icon_gap+widths[n];
		if(n==0 && paired) {
			shell_ink(cr,shell_mix(shell.edge,shell.text,.3),.42);
			cairo_set_line_width(cr,1);
			cairo_move_to(cr,x+9.5,y+3);cairo_line_to(cr,x+9.5,y+h-3);
			cairo_stroke(cr);
			x+=seam_gap;
		}
		g_object_unref(layouts[n]);
	}
}

static void icons_resolve(GtkWidget *widget,struct profile_data *d) {
	if(!d || d->icons) return;
	d->icons=g_ptr_array_new_with_free_func(g_object_unref);
	GtkIconTheme *theme=gtk_icon_theme_get_for_display(gtk_widget_get_display(widget));
	for(char **id=d->app_ids; *id; ++id) {
		g_autofree char *entry=g_strconcat(*id,".desktop",NULL);
		GDesktopAppInfo *info=g_desktop_app_info_new(entry);
		GIcon *icon=info?g_app_info_get_icon(G_APP_INFO(info)):NULL;
		GtkIconPaintable *paint=NULL;
		if(icon && gtk_icon_theme_has_gicon(theme,icon)) paint=gtk_icon_theme_lookup_by_gicon(theme,icon,20,gtk_widget_get_scale_factor(widget),GTK_TEXT_DIR_NONE,0);
		if(!paint) {
			g_clear_object(&paint);
			const char *fallback[]={"application-x-executable",NULL};
			paint=gtk_icon_theme_lookup_icon(theme,*id,fallback,20,gtk_widget_get_scale_factor(widget),GTK_TEXT_DIR_NONE,0);
		}
		if(paint) g_ptr_array_add(d->icons,paint);
		g_clear_object(&info);
	}
}

void profile_draw_chrome(cairo_t *cr,struct profile_rect r,gboolean flat) {
	cutout(cr,r,PROFILE_CORNER);
	if(flat) {
		shell_ink(cr,shell.glass,1);
		cairo_fill_preserve(cr);
	} else {
		cairo_pattern_t *p=cairo_pattern_create_linear(r.x,r.y,r.x,r.y+r.h);
		shell_stop(p,0,shell.header,1);
		shell_stop(p,1,shell.glass,1);
		cairo_set_source(cr,p);cairo_fill_preserve(cr);cairo_pattern_destroy(p);
	}
	shell_ink(cr,shell.edge,1);cairo_set_line_width(cr,1.3);cairo_stroke(cr);
	rim(cr,r);
}

// Silent running: a crescent, filled while the Node runs silent.
static void stealth_glyph(cairo_t *cr,struct profile_rect b,gboolean on,unsigned ink) {
	double cx=b.x+b.w*.5,cy=b.y+b.h*.5;
	cairo_new_path(cr);
	cairo_arc(cr,cx-1,cy,8.5,G_PI*.30,G_PI*1.70);
	cairo_arc_negative(cr,cx+2.9,cy,6.6,G_PI*1.62,G_PI*.38);
	cairo_close_path(cr);
	shell_ink(cr,ink,1);
	if(on) cairo_fill_preserve(cr);
	cairo_set_line_width(cr,1.5);
	cairo_set_line_join(cr,CAIRO_LINE_JOIN_ROUND);
	cairo_stroke(cr);
}

static void draw_profile(GtkSnapshot *snap,GtkWidget *widget,struct profile_layout layout,const char *name,struct profile_data *d,GtkStateFlags button_state,GtkStateFlags stealth_state,GtkStateFlags turn_back_state,GtkStateFlags cryo_state) {
	struct profile_rect r=layout.card,b=layout.fly;
	double extent=PROFILE_RIM_GAP+2;
	graphene_rect_t bounds=GRAPHENE_RECT_INIT(r.x-extent,r.y-extent,r.w+2*extent,r.h+2*extent);
	cairo_t *cr=gtk_snapshot_append_cairo(snap,&bounds);
	double x=r.x+PROFILE_PADDING,y=r.y+PROFILE_PADDING,w=r.w-2*PROFILE_PADDING;
	double rx=x,rw=w;
	if(shell.machined) {
		// A machined card: header plate, chart sheet, then a dark register for the readings.
		struct shell_point card[8],sheet[8],reg[8];
		shell_octagon(card,r.x,r.y,r.w,r.h,PROFILE_CORNER);
		shell_metal(cr,card,8,NULL,0,shell.metal,0,SHELL_SHADOW);
		const double head=r.y+17,inset=shell.fasteners?34:PROFILE_PADDING;
		shell_fastener(cr,r.x+17,head,4.2,FALSE);
		shell_fastener(cr,r.x+r.w-17,head,4.2,FALSE);
		caps_label(cr,"NODE DETAIL",r.x+inset,head,12,2.4,FALSE);
		if(d && d->shortcut) {
			g_autofree char *scope=g_strdup_printf("FLEET / %02d",d->shortcut);
			caps_label(cr,scope,r.x+r.w-inset,head,10.5,2,TRUE);
		}
		shell_groove(cr,r.x+10,r.y+32,r.w-20);
		y=r.y+40;
		const double chart_h=d && *d->description?60:39,art_w=MIN(78.,w*.29);
		shell_octagon(sheet,x,y,w,chart_h,3);
		shell_well(cr,sheet,8,shell_mix(shell.metal,SHELL_WHITE,.42),TRUE,TRUE);
		cairo_save(cr);
		shell_contour(cr,sheet,8,1);
		cairo_clip(cr);
		shell_ink(cr,shell.metal_ink,.09);
		cairo_set_line_width(cr,1);
		for(double gx=x+.5;gx<x+w;gx+=22) {cairo_move_to(cr,gx,y);cairo_line_to(cr,gx,y+chart_h);}
		for(double gy=y+.5;gy<y+chart_h;gy+=22) {cairo_move_to(cr,x,gy);cairo_line_to(cr,x+w,gy);}
		cairo_stroke(cr);
		map_hud_contact_art(cr,layout.stealth.w==0,x+w-art_w-6,y+4,art_w,chart_h-8);
		cairo_restore(cr);
		print_label(cr,name,x+8,y+3,w-art_w-20,23,TRUE,shell.metal_ink);
		if(d && *d->description)
			print_label(cr,d->description,x+8,y+36,w-art_w-18,13,FALSE,shell.metal_ink);
		y+=chart_h+7;
		if(d && (d->reactor || d->cryo || d->created_at || d->last_active || d->loadout || d->today_closed || d->today_open)) {
			double rh=22*((d->reactor || d->cryo)+(d->created_at || d->last_active)+(d->loadout>0)+(d->today_closed || d->today_open));
			shell_octagon(reg,x,y,w,rh+5,3);
			shell_well(cr,reg,8,shell.glass,FALSE,TRUE);
			y+=3;
			rx=x+8;rw=w-16;
		}
	} else {
		profile_draw_chrome(cr,r,FALSE);
		label(cr,name,x,y,w,26,TRUE);y+=36;
		if(d && *d->description) { label(cr,d->description,x,y,w,15,FALSE);y+=24; }
	}
	gint64 now=g_get_real_time()/G_USEC_PER_SEC;
	if(d && d->cryo) {cryo_row(cr,d,rx,y,rw,now);y+=22;}
	else if(d && d->reactor) {reactor_row(cr,d,rx,y,rw);y+=22;}
	if(d && (d->created_at>0 || d->last_active>0)) {profile_stats(cr,d,rx,y,rw,now);y+=22;}
	if(d && d->loadout>0) {
		// Only a real saved loadout gets a row; there is no placeholder.
		PangoLayout *loadout=stat_layout(cr,"Loadout",d->loadout==1?"1 app":"");
		if(d->loadout!=1) {
			g_autofree char *count=g_strdup_printf("%d apps",d->loadout);
			g_object_unref(loadout);
			loadout=stat_layout(cr,"Loadout",count);
		}
		shell_ink(cr,shell_mix(shell.edge,shell.text,.3),1);
		cairo_set_line_width(cr,1);
		int lh;pango_layout_get_pixel_size(loadout,NULL,&lh);
		// Three stacked bars: the saved launch sequence.
		for(int i=0;i<3;i++) {cairo_move_to(cr,rx+1,y+lh*.5-3+3*i);cairo_line_to(cr,rx+10,y+lh*.5-3+3*i);}
		cairo_stroke(cr);
		pango_layout_set_width(loadout,MAX(1,rw-16)*PANGO_SCALE);
		pango_layout_set_ellipsize(loadout,PANGO_ELLIPSIZE_END);
		cairo_move_to(cr,rx+16,y);
		pango_cairo_show_layout(cr,loadout);
		g_object_unref(loadout);
		y+=22;
	}
	if(d && (d->today_closed>0 || d->today_open>0)) {
		// Mission Log time today, including the open visit.
		gint64 today=d->today_closed+(d->today_open>0?MAX((gint64)0,now-d->today_open):0);
		g_autofree char *value=today<60?g_strdup("<1m"):elapsed(now-today,now);
		PangoLayout *row=stat_layout(cr,"Today",value);
		int lh;pango_layout_get_pixel_size(row,NULL,&lh);
		stat_icon(cr,rx,y+lh*.5,FALSE);
		pango_layout_set_width(row,MAX(1,rw-16)*PANGO_SCALE);
		pango_layout_set_ellipsize(row,PANGO_ELLIPSIZE_END);
		cairo_move_to(cr,rx+16,y);
		pango_cairo_show_layout(cr,row);
		g_object_unref(row);
	}
	double row=b.y+(b.h-29)*.5;
	double available=(layout.cryo.w>0?layout.cryo.x:layout.stealth.w>0?layout.stealth.x:b.x)-x-12;
	if(d && d->empty) {
		print_label(cr,"No windows open",x,b.y-29,w,12,FALSE,shell.machined?shell.metal_ink:shell.accent);
	}
	int shown=0;
	if(widget) icons_resolve(widget,d);
	int count=d && d->icons ? (int)d->icons->len : 0;
	int fits=MAX(0,(int)(available/33));
	shown=MIN(count,fits);
	if(count>shown && shown>0) {
		shown--;
		g_autofree char *more=g_strdup_printf("+%d",count-shown);
		print_label(cr,more,x+shown*33,row+7,32,12,FALSE,shell.machined?shell.metal_ink:shell.accent);
	}
	if(d && (d->empty || count)) {
		if(shell.machined) shell_groove(cr,x,b.y-9,w);
		else {
			shell_ink(cr,shell_mix(shell.edge,shell.glass,.35),.75);cairo_set_line_width(cr,1);
			cairo_move_to(cr,x,b.y-8);cairo_line_to(cr,r.x+r.w-PROFILE_PADDING,b.y-8);cairo_stroke(cr);
		}
	}
	for(int i=0;i<shown;i++) {
		cutout(cr,(struct profile_rect){x+i*33,row,28,29},4);
		shell_ink(cr,shell.header,1);cairo_fill_preserve(cr);
		shell_ink(cr,shell_mix(shell.edge,shell.glass,.5),1);cairo_stroke(cr);
	}
	struct profile_rect st=layout.stealth;
	if (st.w>0) {
		unsigned ink=shell.text;
		if(shell.machined) ink=shell_key(cr,st.x,st.y,st.w,st.h,4,key_state(stealth_state));
		else analog_button_paint(cr,st.x,st.y,st.w,st.h,stealth_state);
		stealth_glyph(cr,st,(stealth_state&GTK_STATE_FLAG_CHECKED)!=0,ink);
	}
	struct profile_rect cryo=layout.cryo;
	if(cryo.w>0) {
		// Checked while asleep: the key then thaws the Node.
		gboolean asleep=(cryo_state&GTK_STATE_FLAG_CHECKED)!=0;
		unsigned ink=asleep?shell.ice:shell.text;
		if(shell.machined) ink=shell_key(cr,cryo.x,cryo.y,cryo.w,cryo.h,4,key_state(cryo_state));
		else analog_button_paint(cr,cryo.x,cryo.y,cryo.w,cryo.h,cryo_state);
		if(asleep && shell.machined) ink=shell.focus_metal;
		profile_snowflake(cr,cryo.x+cryo.w*.5,cryo.y+cryo.h*.5,8,ink,1);
	}
	struct profile_rect back=layout.turn_back;
	if(back.w>0) {
		unsigned ink=shell_mix(shell.accent,SHELL_WHITE,.3);
		if(shell.machined) ink=shell_key(cr,back.x,back.y,back.w,back.h,4,key_state(turn_back_state));
		else analog_button_paint(cr,back.x,back.y,back.w,back.h,turn_back_state);
		double cx=back.x+back.w*.5,cy=back.y+back.h*.5;
		cairo_save(cr);
		cairo_translate(cr,cx,cy);
		shell_ink(cr,ink,1);
		cairo_set_line_width(cr,2);
		cairo_set_line_cap(cr,CAIRO_LINE_CAP_ROUND);
		cairo_set_line_join(cr,CAIRO_LINE_JOIN_ROUND);
		cairo_move_to(cr,-3,-7);cairo_line_to(cr,-8,-2);cairo_line_to(cr,-3,3);
		cairo_move_to(cr,-8,-2);cairo_line_to(cr,3,-2);
		cairo_arc(cr,3,3,5,-G_PI/2,G_PI/2);cairo_line_to(cr,0,8);
		cairo_stroke(cr);
		cairo_restore(cr);
	}
	if(shell.machined) {
		// Connect is the card's primary action.
		const unsigned ink=shell_key(cr,b.x,b.y,b.w,b.h,4,key_state(button_state)|SHELL_KEY_PRIMARY);
		print_label(cr,"Connect  ↗",b.x+14,b.y+(b.h-3)*.5-9,b.w-20,14,FALSE,ink);
	} else {
		analog_button_paint(cr,b.x,b.y,b.w,b.h,button_state);
		cairo_save(cr);cairo_translate(cr,b.x+b.w*.5,b.y+b.h*.5);cairo_rotate(cr,.60);
		shell_ink(cr,shell.text,1);
		cairo_move_to(cr,0,-13);cairo_curve_to(cr,7,-8,6,-1,4,4);
		cairo_line_to(cr,7,8);cairo_line_to(cr,7,12);cairo_line_to(cr,2,10);
		cairo_line_to(cr,-2,10);cairo_line_to(cr,-7,12);cairo_line_to(cr,-7,8);cairo_line_to(cr,-4,4);
		cairo_curve_to(cr,-6,-1,-7,-8,0,-13);cairo_close_path(cr);cairo_fill(cr);
		cairo_arc(cr,0,-4,2.3,0,2*G_PI);shell_ink(cr,shell.active_header,1);cairo_fill(cr);
		cairo_restore(cr);
	}
	cairo_destroy(cr);
	for(int i=0;i<shown;i++) {
		graphene_point_t pos=GRAPHENE_POINT_INIT(x+i*33+4,row+4.5);
		gtk_snapshot_save(snap);gtk_snapshot_translate(snap,&pos);
		gdk_paintable_snapshot(GDK_PAINTABLE(g_ptr_array_index(d->icons,i)),snap,20,20);
		gtk_snapshot_restore(snap);
	}
}


void profile_snapshot(GtkSnapshot *snap,GtkWidget *widget,struct profile_layout layout,const char *name,struct profile_data *d,GtkStateFlags button_state,GtkStateFlags stealth_state,GtkStateFlags turn_back_state,GtkStateFlags cryo_state) {
	if(!d) { draw_profile(snap,widget,layout,name,NULL,button_state,stealth_state,turn_back_state,cryo_state); return; }
	gint64 now=g_get_real_time()/G_USEC_PER_SEC;
	gint64 age=d->created_at>0?MAX((gint64)0,now-d->created_at)/60:-1;
	gint64 active=d->last_active>0?MAX((gint64)0,now-d->last_active)/60:-1;
	int scale=widget?gtk_widget_get_scale_factor(widget):1;
	if(d->paint_scale!=scale) g_clear_pointer(&d->icons,g_ptr_array_unref);
	struct profile_rect r=layout.card;
	const int reactor[5]={d->reactor,d->reactor_hot,d->reactor_cpu,d->reactor_ram,d->reactor_level};
	gint64 cryo_min=d->cryo>0?MAX((gint64)0,now-d->cryo)/60:-1;
	if(!d->paint || d->theme_generation!=shell_generation || d->paint_width!=r.w || d->paint_height!=r.h ||
			memcmp(reactor,d->painted_reactor,sizeof reactor)!=0 ||
			d->paint_scale!=scale || d->button_state!=button_state || d->stealth_state!=stealth_state || d->turn_back_state!=turn_back_state ||
			d->age_min!=age || d->activity_min!=active || d->cryo_state!=cryo_state || d->cryo_min!=cryo_min) {
		g_clear_pointer(&d->paint,gsk_render_node_unref);
		layout.card.x=layout.card.y=0;
		layout.fly.x-=r.x;layout.fly.y-=r.y;
		layout.stealth.x-=r.x;layout.stealth.y-=r.y;
		layout.turn_back.x-=r.x;layout.turn_back.y-=r.y;
		layout.cryo.x-=r.x;layout.cryo.y-=r.y;
		GtkSnapshot *cache=gtk_snapshot_new();
		draw_profile(cache,widget,layout,name,d,button_state,stealth_state,turn_back_state,cryo_state);
		d->button_state=button_state;d->stealth_state=stealth_state;d->turn_back_state=turn_back_state;
		d->cryo_state=cryo_state;d->cryo_min=cryo_min;
		d->paint=gtk_snapshot_free_to_node(cache);
		d->paint_width=r.w;d->paint_height=r.h;d->paint_scale=scale;
		d->theme_generation=shell_generation;
		d->age_min=age;d->activity_min=active;
		memcpy(d->painted_reactor,reactor,sizeof reactor);
	}
	if(d->paint) {
		graphene_point_t at=GRAPHENE_POINT_INIT(r.x,r.y);
		gtk_snapshot_save(snap);gtk_snapshot_translate(snap,&at);
		gtk_snapshot_append_node(snap,d->paint);gtk_snapshot_restore(snap);
	}
}
