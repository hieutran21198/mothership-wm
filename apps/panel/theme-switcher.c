//go:build linux && cgo && panel

#include "theme-switcher.h"
#include "analog-button.h"
#include "native.h"
#include "shell-type.h"
#include <math.h>
#include <stdlib.h>

extern int panelThemeOpen(void);
extern char *panelThemePreview(int);
extern int panelThemeApply(uint32_t);
extern void panelThemeClose(int);

struct theme_card {
	GtkWidget *button,*thumbnail,*status;
	cairo_surface_t *wallpaper;
	unsigned metal,glass,edge,focus;
	gboolean machined;
};

static GtkWidget *pane,*title,*cards,*browse,*cancel,*apply,*message;
static GtkWidget *cancel_label,*apply_label;
static GPtrArray *choices;
static struct shell_palette active_colors;
static char *active_ui,*active_display;
static int current,selected,card_width=224,thumb_height=88;
static uint32_t next_serial,pending;
static void (*closed)(void);

static void label_type(GtkWidget *label,const char *family,double size,unsigned ink,PangoWeight weight) {
	PangoAttrList *attrs=pango_attr_list_new();
	pango_attr_list_insert(attrs,pango_attr_family_new(family));
	pango_attr_list_insert(attrs,pango_attr_size_new_absolute((int)(size*PANGO_SCALE)));
	pango_attr_list_insert(attrs,pango_attr_weight_new(weight));
	pango_attr_list_insert(attrs,pango_attr_foreground_new(((ink>>16)&255)*257,((ink>>8)&255)*257,(ink&255)*257));
	gtk_label_set_attributes(GTK_LABEL(label),attrs);
	pango_attr_list_unref(attrs);
}

static void board_face(GtkDrawingArea *area,cairo_t *cr,int w,int h,gpointer data) {
	(void)area;(void)data;
	struct shell_point outline[8];
	shell_octagon(outline,0,0,w,h,12);
	shell_contour(cr,outline,8,.5);
	shell_ink(cr,shell_mix(active_colors.glass,active_colors.well,.36),.98);
	cairo_fill_preserve(cr);
	shell_ink(cr,active_colors.edge,.84);
	cairo_set_line_width(cr,1);
	cairo_stroke(cr);
}

static void footer_rule(GtkDrawingArea *area,cairo_t *cr,int w,int h,gpointer data) {
	(void)area;(void)data;
	shell_ink(cr,active_colors.edge,.42);
	cairo_rectangle(cr,0,0,w,h);
	cairo_fill(cr);
}

static void key_face(GtkDrawingArea *area,cairo_t *cr,int w,int h,gpointer data) {
	(void)area;
	struct shell_point outline[8];
	shell_octagon(outline,0,0,w,h,2);
	shell_contour(cr,outline,8,.5);
	shell_ink(cr,shell_mix(active_colors.glass,active_colors.edge,.18),1);
	cairo_fill_preserve(cr);
	shell_ink(cr,active_colors.edge,.65);
	cairo_set_line_width(cr,1);
	cairo_stroke(cr);
	PangoLayout *layout=pango_cairo_create_layout(cr);
	PangoFontDescription *font=shell_font_description(active_ui,11,PANGO_WEIGHT_SEMIBOLD);
	pango_layout_set_font_description(layout,font);
	pango_font_description_free(font);
	pango_layout_set_text(layout,data,-1);
	int tw,th;
	pango_layout_get_pixel_size(layout,&tw,&th);
	shell_ink(cr,active_colors.text,1);
	cairo_move_to(cr,(w-tw)*.5,(h-th)*.5);
	pango_cairo_show_layout(cr,layout);
	g_object_unref(layout);
}

static GtkWidget *keycap(const char *key,int width) {
	GtkWidget *area=gtk_drawing_area_new();
	gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(area),width);
	gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(area),17);
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(area),key_face,(gpointer)key,NULL);
	gtk_widget_set_valign(area,GTK_ALIGN_CENTER);
	gtk_widget_set_can_target(area,FALSE);
	return area;
}

static void sample_face(GtkDrawingArea *area,cairo_t *cr,int w,int h,gpointer data) {
	(void)area;
	const struct theme_card *card=data;
	struct shell_point frame[8];
	shell_octagon(frame,0,0,w,h,4);
	shell_contour(cr,frame,8,0);
	cairo_clip(cr);
	shell_ink(cr,card->glass,1);
	cairo_paint(cr);
	if(card->wallpaper) {
		int iw=cairo_image_surface_get_width(card->wallpaper),ih=cairo_image_surface_get_height(card->wallpaper);
		double scale=MAX((double)w/iw,(double)h/ih);
		cairo_save(cr);
		cairo_translate(cr,(w-iw*scale)/2,(h-ih*scale)/2);
		cairo_scale(cr,scale,scale);
		cairo_set_source_surface(cr,card->wallpaper,0,0);
		cairo_paint(cr);
		cairo_restore(cr);
	}
	shell_octagon(frame,3,3,w-6,h-16,4);
	shell_contour(cr,frame,8,.5);
	shell_ink(cr,card->machined?card->metal:card->edge,1);
	cairo_set_line_width(cr,card->machined?3:1);
	cairo_stroke(cr);

	double x=w*.17,y=h-14,dock=w*.66;
	struct shell_point rail[]={
		{x+5,y+3},{x+dock*.23-3,y+3},{x+dock*.23,y},
		{x+dock*.77,y},{x+dock*.77+3,y+3},{x+dock-5,y+3},
		{x+dock,y+8},{x+dock-4,y+12},{x+4,y+12},{x,y+8},
	};
	shell_metal(cr,rail,G_N_ELEMENTS(rail),NULL,0,card->metal,0,SHELL_NO_GRAIN);
	shell_octagon(frame,x+dock*.25,y+2,dock*.5,8,2);
	shell_contour(cr,frame,8,0);
	shell_ink(cr,card->glass,1);
	cairo_fill(cr);
	shell_ink(cr,card->focus,.78);
	for(int i=0;i<6;i++) cairo_rectangle(cr,x+dock*.28+i*dock*.037,y+7-i%3,MAX(1.,dock*.015),2+i%3);
	cairo_fill(cr);
}

static void free_card(gpointer data) {
	struct theme_card *card=data;
	g_clear_pointer(&card->wallpaper,cairo_surface_destroy);
	g_free(card);
}

gboolean theme_switcher_visible(void) {return pane && gtk_widget_get_visible(pane);}
GtkWidget *theme_switcher_widget(void) {return pane;}

static void describe(void) {
	for(guint i=0;i<choices->len;i++) {
		struct theme_card *card=g_ptr_array_index(choices,i);
		analog_button_on(card->button,(int)i==selected);
		gtk_label_set_text(GTK_LABEL(card->status),(int)i==current?"✓ Current":(int)i==selected?"Previewing":"");
		gtk_widget_set_sensitive(card->button,!pending);
	}
	gtk_widget_set_sensitive(apply,!pending && selected!=current);
	gtk_widget_set_opacity(apply,gtk_widget_get_sensitive(apply)?1.:.5);
	gtk_widget_set_sensitive(cancel,!pending);
}

static void show_message(const char *error) {
	gtk_label_set_text(GTK_LABEL(message),error);
	gtk_widget_set_visible(message,*error!='\0');
}

static void select_card(int index,gboolean focus) {
	if(pending || index<0 || (guint)index>=choices->len) return;
	if(index!=selected) {
		char *error=panelThemePreview(index);
		if(error) {
			show_message(error);
			free(error);
			return;
		}
		selected=index;
		show_message("");
		describe();
	}
	if(focus) {
		struct theme_card *card=g_ptr_array_index(choices,selected);
		gtk_widget_grab_focus(card->button);
		gtk_window_set_focus_visible(GTK_WINDOW(gtk_widget_get_root(pane)),TRUE);
	}
}

static void card_clicked(GtkButton *button,gpointer data) {
	(void)button;
	select_card(GPOINTER_TO_INT(data),FALSE);
}

void theme_switcher_add(const char *name,const char *description,gboolean machined,
		unsigned metal,unsigned glass,unsigned edge,unsigned focus,const unsigned char *png,size_t size) {
	struct theme_card *card=g_new0(struct theme_card,1);
	card->machined=machined;
	card->metal=metal;card->glass=glass;card->edge=edge;card->focus=focus;
	if(size) {
		cairo_surface_t *image=wallpaper_prepare(png,size);
		if(image) {
			int iw=cairo_image_surface_get_width(image),ih=cairo_image_surface_get_height(image);
			double scale=MIN(1.,MIN(320./iw,180./ih));
			card->wallpaper=cairo_image_surface_create(CAIRO_FORMAT_RGB24,
				MAX(1,(int)round(iw*scale)),MAX(1,(int)round(ih*scale)));
			cairo_t *cr=cairo_create(card->wallpaper);
			cairo_scale(cr,scale,scale);
			cairo_set_source_surface(cr,image,0,0);
			cairo_pattern_set_filter(cairo_get_source(cr),CAIRO_FILTER_BILINEAR);
			cairo_paint(cr);
			cairo_destroy(cr);
			cairo_surface_destroy(image);
		}
	}
	card->thumbnail=gtk_drawing_area_new();
	gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(card->thumbnail),thumb_height);
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(card->thumbnail),sample_face,card,NULL);

	GtkWidget *body=gtk_box_new(GTK_ORIENTATION_VERTICAL,4);
	gtk_box_append(GTK_BOX(body),card->thumbnail);
	GtkWidget *row=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,5);
	GtkWidget *label=gtk_label_new(name);
	gtk_label_set_ellipsize(GTK_LABEL(label),PANGO_ELLIPSIZE_END);
	gtk_label_set_xalign(GTK_LABEL(label),0);
	gtk_widget_set_hexpand(label,TRUE);
	label_type(label,active_ui,16,active_colors.text,PANGO_WEIGHT_SEMIBOLD);
	gtk_box_append(GTK_BOX(row),label);
	card->status=gtk_label_new("");
	label_type(card->status,active_ui,11,active_colors.focus,PANGO_WEIGHT_SEMIBOLD);
	gtk_box_append(GTK_BOX(row),card->status);
	gtk_box_append(GTK_BOX(body),row);
	GtkWidget *detail=gtk_label_new(description);
	gtk_label_set_xalign(GTK_LABEL(detail),0);
	gtk_label_set_ellipsize(GTK_LABEL(detail),PANGO_ELLIPSIZE_END);
	label_type(detail,active_ui,11,shell_mix(active_colors.text,active_colors.edge,.22),PANGO_WEIGHT_NORMAL);
	gtk_box_append(GTK_BOX(body),detail);
	card->button=gtk_button_new();
	gtk_button_set_child(GTK_BUTTON(card->button),body);
	gtk_accessible_update_property(GTK_ACCESSIBLE(card->button),GTK_ACCESSIBLE_PROPERTY_LABEL,name,
		GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,description,-1);
	analog_button_style(card->button,8,8);
	analog_button_palette(card->button,&active_colors);
	gtk_widget_set_size_request(card->button,card_width,-1);
	g_signal_connect(card->button,"clicked",G_CALLBACK(card_clicked),GINT_TO_POINTER(choices->len));
	gtk_box_append(GTK_BOX(cards),card->button);
	g_ptr_array_add(choices,card);
}

static void finish(gboolean commit) {
	gtk_widget_set_visible(pane,FALSE);
	panelThemeClose(commit);
	closed();
}

void theme_switcher_cancel(void) {
	if(theme_switcher_visible() && !pending) finish(FALSE);
}

static void cancel_clicked(GtkButton *button,gpointer data) {
	(void)button;(void)data;
	theme_switcher_cancel();
}

static void apply_clicked(GtkButton *button,gpointer data) {
	(void)button;(void)data;
	if(pending || selected==current) return;
	if(++next_serial==0) ++next_serial;
	if(!panelThemeApply(next_serial)) {
		show_message("The compositor is unavailable. Try again from Home.");
		return;
	}
	pending=next_serial;
	show_message("Applying theme…");
	describe();
}

void theme_switcher_result(uint32_t serial,const char *error) {
	if(!pending || serial!=pending) return;
	pending=0;
	if(!*error) {finish(TRUE);return;}
	panelThemePreview(current);
	selected=current;
	describe();
	show_message(error);
	select_card(current,TRUE);
}

void theme_switcher_disconnected(void) {
	pending=0;
	theme_switcher_cancel();
}

gboolean theme_switcher_key(guint key,GdkModifierType mods) {
	if(!theme_switcher_visible()) return FALSE;
	if(mods&(GDK_CONTROL_MASK|GDK_ALT_MASK|GDK_SUPER_MASK|GDK_META_MASK|GDK_HYPER_MASK)) return FALSE;
	guint lower=gdk_keyval_to_lower(key);
	if(lower==GDK_KEY_t || key==GDK_KEY_Escape) {theme_switcher_cancel();return TRUE;}
	if(pending) return TRUE;
	if(key==GDK_KEY_Tab || key==GDK_KEY_ISO_Left_Tab) {
		struct theme_card *card=g_ptr_array_index(choices,selected);
		GtkWidget *targets[]={card->button,cancel,apply};
		int count=gtk_widget_get_sensitive(apply)?3:2;
		int direction=(key==GDK_KEY_ISO_Left_Tab || (mods&GDK_SHIFT_MASK))?-1:1;
		int focused=0;
		for(int i=0;i<count;i++)
			if(gtk_widget_has_focus(targets[i])) {focused=i;break;}
		gtk_widget_grab_focus(targets[(focused+count+direction)%count]);
		return TRUE;
	}
	if(lower==GDK_KEY_a || lower==GDK_KEY_d || key==GDK_KEY_Left || key==GDK_KEY_Right) {
		int count=(int)choices->len;
		select_card((selected+count+(lower==GDK_KEY_a || key==GDK_KEY_Left?-1:1))%count,TRUE);
		return TRUE;
	}
	if(key==GDK_KEY_Return || key==GDK_KEY_KP_Enter) {
		if(!gtk_widget_has_focus(cancel) && !gtk_widget_has_focus(apply)) {
			apply_clicked(NULL,NULL);
			return TRUE;
		}
	}
	return FALSE;
}

static GtkWidget *action(const char *name,const char *key,int key_width,GtkWidget **label,GCallback activate) {
	GtkWidget *button=gtk_button_new();
	GtkWidget *row=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,7);
	*label=gtk_label_new(name);
	gtk_box_append(GTK_BOX(row),*label);
	gtk_box_append(GTK_BOX(row),keycap(key,key_width));
	gtk_button_set_child(GTK_BUTTON(button),row);
	gtk_accessible_update_property(GTK_ACCESSIBLE(button),GTK_ACCESSIBLE_PROPERTY_LABEL,name,-1);
	analog_button_style(button,12,7);
	analog_button_palette(button,&active_colors);
	g_signal_connect(button,"clicked",activate,NULL);
	return button;
}

void theme_switcher_init(GtkOverlay *root,void (*on_close)(void)) {
	closed=on_close;
	choices=g_ptr_array_new_with_free_func(free_card);
	pane=gtk_overlay_new();
	gtk_widget_set_halign(pane,GTK_ALIGN_CENTER);
	gtk_widget_set_valign(pane,GTK_ALIGN_END);
	gtk_widget_set_visible(pane,FALSE);
	GtkWidget *backdrop=gtk_drawing_area_new();
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(backdrop),board_face,NULL,NULL);
	gtk_widget_set_can_target(backdrop,FALSE);
	gtk_overlay_set_child(GTK_OVERLAY(pane),backdrop);

	GtkWidget *body=gtk_box_new(GTK_ORIENTATION_VERTICAL,10);
	gtk_widget_set_margin_start(body,18);gtk_widget_set_margin_end(body,18);
	gtk_widget_set_margin_top(body,16);gtk_widget_set_margin_bottom(body,14);
	title=gtk_label_new("Theme switcher");
	gtk_label_set_xalign(GTK_LABEL(title),0);
	gtk_box_append(GTK_BOX(body),title);

	GtkWidget *scroller=gtk_scrolled_window_new();
	gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroller),GTK_POLICY_AUTOMATIC,GTK_POLICY_NEVER);
	gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(scroller),TRUE);
	cards=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8);
	gtk_box_set_homogeneous(GTK_BOX(cards),TRUE);
	gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroller),cards);
	gtk_box_append(GTK_BOX(body),scroller);

	message=gtk_label_new("");
	gtk_label_set_xalign(GTK_LABEL(message),0);
	gtk_label_set_ellipsize(GTK_LABEL(message),PANGO_ELLIPSIZE_END);
	gtk_widget_set_visible(message,FALSE);
	gtk_box_append(GTK_BOX(body),message);
	GtkWidget *rule=gtk_drawing_area_new();
	gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(rule),1);
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(rule),footer_rule,NULL,NULL);
	gtk_box_append(GTK_BOX(body),rule);
	GtkWidget *footer=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,6);
	gtk_box_append(GTK_BOX(footer),keycap("A",18));
	gtk_box_append(GTK_BOX(footer),keycap("D",18));
	browse=gtk_label_new("Browse");
	gtk_label_set_xalign(GTK_LABEL(browse),0);
	gtk_widget_set_hexpand(browse,TRUE);
	gtk_box_append(GTK_BOX(footer),browse);
	cancel=action("Cancel","Esc",24,&cancel_label,G_CALLBACK(cancel_clicked));
	apply=action("Apply","↵",18,&apply_label,G_CALLBACK(apply_clicked));
	gtk_box_append(GTK_BOX(footer),cancel);
	gtk_box_append(GTK_BOX(footer),apply);
	gtk_box_append(GTK_BOX(body),footer);
	gtk_overlay_add_overlay(GTK_OVERLAY(pane),body);
	gtk_overlay_set_measure_overlay(GTK_OVERLAY(pane),body,TRUE);
	gtk_overlay_add_overlay(root,pane);
}

void theme_switcher_layout(int width,int height,int bottom) {
	if(!pane) return;
	int board=CLAMP(width-24,1,516);
	gtk_widget_set_size_request(pane,board,-1);
	gtk_widget_set_margin_bottom(pane,bottom);
	card_width=MAX(96,(board-36-8)/2);
	thumb_height=CLAMP(height-bottom-158,40,88);
	for(guint i=0;i<choices->len;i++) {
		struct theme_card *card=g_ptr_array_index(choices,i);
		gtk_widget_set_size_request(card->button,card_width,-1);
		gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(card->thumbnail),thumb_height);
	}
}

gboolean theme_switcher_open(void) {
	if(!pane || theme_switcher_visible()) return FALSE;
	active_colors=shell;
	g_free(active_ui);g_free(active_display);
	active_ui=g_strdup(shell_ui_font);
	active_display=g_strdup(shell_display_font);
	label_type(title,active_display,24,active_colors.text,PANGO_WEIGHT_NORMAL);
	label_type(browse,active_ui,12,active_colors.text,PANGO_WEIGHT_NORMAL);
	label_type(message,active_ui,12,active_colors.text,PANGO_WEIGHT_SEMIBOLD);
	label_type(cancel_label,active_ui,13,active_colors.text,PANGO_WEIGHT_SEMIBOLD);
	label_type(apply_label,active_ui,13,active_colors.focus,PANGO_WEIGHT_SEMIBOLD);
	GtkWidget *child;
	while((child=gtk_widget_get_first_child(cards))) gtk_box_remove(GTK_BOX(cards),child);
	g_ptr_array_set_size(choices,0);
	current=selected=panelThemeOpen();
	show_message("");
	describe();
	gtk_widget_set_visible(pane,TRUE);
	select_card(current,TRUE);
	return TRUE;
}
