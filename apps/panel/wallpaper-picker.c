//go:build linux && cgo && panel

#include "wallpaper-picker.h"
#include "analog-button.h"
#include "native.h"
#include "shell-type.h"
#include "../../internal/shellpaint/paint.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

extern void panelWallpaperOpen(void);
extern void panelWallpaperSelect(int);
extern void panelWallpaperSource(int);
extern void panelWallpaperFit(int);
extern void panelWallpaperVideo(int);
extern void panelWallpaperInterval(int);
extern void panelWallpaperOrder(int);
extern void panelWallpaperScan(char *);
extern void panelWallpaperTransport(int);
extern char *panelWallpaperApply(void);
extern void panelWallpaperClose(int);

enum {SOURCE_COUNT=3,FIT_COUNT=2,INTERVAL_COUNT=5,ORDER_COUNT=2};
static const char *source_names[SOURCE_COUNT]={"Pack default","Single","Slideshow"};
static const char *fit_names[FIT_COUNT]={"Cover","Contain"};
static const char *interval_names[INTERVAL_COUNT]={"5m","15m","30m","1h","4h"};
static const char *order_names[ORDER_COUNT]={"Name","Shuffle"};

struct wallpaper_card {
	GtkWidget *button,*thumb,*name,*status;
	cairo_surface_t *image;
	char *kind;
};

static GtkWidget *pane,*title,*meta,*folder,*folder_well,*browse,*rescan,*message,*scroller,*grid,*strip;
static GtkWidget *readout,*video,*cancel,*apply,*prev,*pause_button,*next;
static GtkWidget *sources[SOURCE_COUNT],*fits[FIT_COUNT],*intervals[INTERVAL_COUNT],*orders[ORDER_COUNT];
static GPtrArray *cards,*labels,*captions;
static struct shell_palette colors;
static char *ui_font,*display_font;
static struct wallpaper_picker_state state;
static int columns=4,card_width=140,grid_height=184;
static gboolean browsing,describing;
static void cancel_browse(void);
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

static unsigned muted(void) {return shell_mix(colors.text,colors.edge,.3);}

static void board_face(GtkDrawingArea *area,cairo_t *cr,int w,int h,gpointer data) {
	(void)area;(void)data;
	struct shell_point outline[8];
	shell_octagon(outline,0,0,w,h,12);
	shell_contour(cr,outline,8,.5);
	shell_ink(cr,shell_mix(colors.glass,colors.well,.36),.98);
	cairo_fill_preserve(cr);
	shell_ink(cr,colors.edge,.84);
	cairo_set_line_width(cr,1);
	cairo_stroke(cr);
}

static void well_face(GtkDrawingArea *area,cairo_t *cr,int w,int h,gpointer data) {
	(void)area;(void)data;
	struct shell_point outline[8];
	shell_octagon(outline,0,0,w,h,5);
	shell_contour(cr,outline,8,.5);
	shell_ink(cr,shell_mix(colors.well,colors.glass,.22),1);
	cairo_fill_preserve(cr);
	gboolean focused=folder && gtk_widget_has_focus(GTK_WIDGET(gtk_editable_get_delegate(GTK_EDITABLE(folder))));
	shell_ink(cr,focused?colors.focus:colors.edge,focused?1:.48);
	cairo_set_line_width(cr,1);
	cairo_stroke(cr);
}

static void rule_face(GtkDrawingArea *area,cairo_t *cr,int w,int h,gpointer data) {
	(void)area;(void)data;
	shell_ink(cr,colors.edge,.42);
	cairo_rectangle(cr,0,0,w,h);
	cairo_fill(cr);
}

static void key_face(GtkDrawingArea *area,cairo_t *cr,int w,int h,gpointer data) {
	(void)area;
	struct shell_point outline[8];
	shell_octagon(outline,0,0,w,h,2);
	shell_contour(cr,outline,8,.5);
	shell_ink(cr,shell_mix(colors.glass,colors.edge,.18),1);
	cairo_fill_preserve(cr);
	shell_ink(cr,colors.edge,.65);
	cairo_set_line_width(cr,1);
	cairo_stroke(cr);
	PangoLayout *layout=pango_cairo_create_layout(cr);
	PangoFontDescription *font=shell_font_description(ui_font,11,PANGO_WEIGHT_SEMIBOLD);
	pango_layout_set_font_description(layout,font);
	pango_font_description_free(font);
	pango_layout_set_text(layout,data,-1);
	int tw,th;
	pango_layout_get_pixel_size(layout,&tw,&th);
	shell_ink(cr,colors.text,1);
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

static void thumb_face(GtkDrawingArea *area,cairo_t *cr,int w,int h,gpointer data) {
	(void)area;
	const struct wallpaper_card *card=data;
	struct shell_point frame[8];
	shell_octagon(frame,0,0,w,h,3);
	shell_contour(cr,frame,8,0);
	cairo_save(cr);
	cairo_clip(cr);
	shell_ink(cr,colors.well,1);
	cairo_paint(cr);
	if(card->image) {
		int iw=cairo_image_surface_get_width(card->image),ih=cairo_image_surface_get_height(card->image);
		double scale=MAX((double)w/iw,(double)h/ih);
		cairo_translate(cr,(w-iw*scale)/2,(h-ih*scale)/2);
		cairo_scale(cr,scale,scale);
		cairo_set_source_surface(cr,card->image,0,0);
		cairo_pattern_set_filter(cairo_get_source(cr),CAIRO_FILTER_BILINEAR);
		cairo_paint(cr);
	} else if(strcmp(card->kind,"MP4")==0) {
		// No decoded frame: a play mark identifies a clip.
		double s=MIN(w,h)*.22,x=w*.5,y=h*.5;
		shell_ink(cr,shell_mix(colors.text,colors.edge,.4),.8);
		cairo_move_to(cr,x-s*.45,y-s*.6);
		cairo_line_to(cr,x+s*.6,y);
		cairo_line_to(cr,x-s*.45,y+s*.6);
		cairo_close_path(cr);
		cairo_fill(cr);
	}
	cairo_restore(cr);
	PangoLayout *layout=pango_cairo_create_layout(cr);
	PangoFontDescription *font=shell_font_description(ui_font,9.5,PANGO_WEIGHT_SEMIBOLD);
	pango_layout_set_font_description(layout,font);
	pango_font_description_free(font);
	pango_layout_set_text(layout,card->kind,-1);
	int tw,th;
	pango_layout_get_pixel_size(layout,&tw,&th);
	double bx=w-tw-14,by=4;
	shell_octagon(frame,bx,by,tw+10,th+2,2);
	shell_contour(cr,frame,8,0);
	shell_ink(cr,colors.well,.84);
	cairo_fill(cr);
	shell_ink(cr,colors.text,1);
	cairo_move_to(cr,bx+5,by+1);
	pango_cairo_show_layout(cr,layout);
	g_object_unref(layout);
}

static void free_card(gpointer data) {
	struct wallpaper_card *card=data;
	g_clear_pointer(&card->image,cairo_surface_destroy);
	g_free(card->kind);
	g_free(card);
}

gboolean wallpaper_picker_visible(void) {return pane && gtk_widget_get_visible(pane);}
gboolean wallpaper_picker_browsing(void) {return browsing;}
GtkWidget *wallpaper_picker_widget(void) {return pane;}

static int thumb_height(void) {return MAX(30,(card_width-10)*9/16);}

static void place_cards(void) {
	for(guint i=0;i<cards->len;i++) {
		struct wallpaper_card *card=g_ptr_array_index(cards,i);
		GtkWidget *button=card->button;
		g_object_ref(button);
		if(gtk_widget_get_parent(button)) gtk_grid_remove(GTK_GRID(grid),button);
		gtk_grid_attach(GTK_GRID(grid),button,(int)i%columns,(int)i/columns,1,1);
		g_object_unref(button);
		gtk_widget_set_size_request(button,card_width,-1);
		gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(card->thumb),thumb_height());
	}
}

static void card_clicked(GtkButton *button,gpointer data) {
	(void)button;
	if(!describing) panelWallpaperSelect(GPOINTER_TO_INT(data));
}

static void focus_card(int index) {
	if(index<0 || (guint)index>=cards->len) return;
	struct wallpaper_card *card=g_ptr_array_index(cards,index);
	gtk_widget_grab_focus(card->button);
	gtk_window_set_focus_visible(GTK_WINDOW(gtk_widget_get_root(pane)),TRUE);
	// Keep the focused row inside the scrolled grid.
	GtkAdjustment *adj=gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(scroller));
	graphene_rect_t bounds;
	if(gtk_widget_compute_bounds(card->button,grid,&bounds)) {
		double top=gtk_adjustment_get_value(adj),page=gtk_adjustment_get_page_size(adj);
		if(bounds.origin.y<top) gtk_adjustment_set_value(adj,bounds.origin.y);
		else if(bounds.origin.y+bounds.size.height>top+page)
			gtk_adjustment_set_value(adj,bounds.origin.y+bounds.size.height-page);
	}
}

void wallpaper_picker_reset(const char *dir) {
	GtkWidget *child;
	while((child=gtk_widget_get_first_child(grid))) gtk_grid_remove(GTK_GRID(grid),child);
	g_ptr_array_set_size(cards,0);
	if(dir) gtk_editable_set_text(GTK_EDITABLE(folder),dir);
}

void wallpaper_picker_add(const char *name,const char *kind) {
	struct wallpaper_card *card=g_new0(struct wallpaper_card,1);
	card->kind=g_strdup(kind);
	card->thumb=gtk_drawing_area_new();
	gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(card->thumb),thumb_height());
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(card->thumb),thumb_face,card,NULL);
	GtkWidget *body=gtk_box_new(GTK_ORIENTATION_VERTICAL,4);
	gtk_box_append(GTK_BOX(body),card->thumb);
	GtkWidget *row=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,4);
	card->name=gtk_label_new(name);
	gtk_label_set_ellipsize(GTK_LABEL(card->name),PANGO_ELLIPSIZE_MIDDLE);
	gtk_label_set_xalign(GTK_LABEL(card->name),0);
	gtk_widget_set_hexpand(card->name,TRUE);
	label_type(card->name,ui_font,11,colors.text,PANGO_WEIGHT_NORMAL);
	gtk_box_append(GTK_BOX(row),card->name);
	card->status=gtk_label_new("");
	label_type(card->status,ui_font,10,colors.focus,PANGO_WEIGHT_SEMIBOLD);
	gtk_box_append(GTK_BOX(row),card->status);
	gtk_box_append(GTK_BOX(body),row);
	card->button=gtk_button_new();
	gtk_button_set_child(GTK_BUTTON(card->button),body);
	char *description=g_strdup_printf("%s wallpaper",kind);
	gtk_accessible_update_property(GTK_ACCESSIBLE(card->button),GTK_ACCESSIBLE_PROPERTY_LABEL,name,
		GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,description,-1);
	g_free(description);
	analog_button_style(card->button,5,5);
	analog_button_palette(card->button,&colors);
	g_signal_connect(card->button,"clicked",G_CALLBACK(card_clicked),GINT_TO_POINTER(cards->len));
	gtk_widget_set_size_request(card->button,card_width,-1);
	g_ptr_array_add(cards,card);
	gtk_grid_attach(GTK_GRID(grid),card->button,(int)(cards->len-1)%columns,(int)(cards->len-1)/columns,1,1);
}

void wallpaper_picker_thumbnail(int index,const unsigned char *bgra,int w,int h) {
	if(!cards || index<0 || (guint)index>=cards->len) return;
	struct wallpaper_card *card=g_ptr_array_index(cards,index);
	g_clear_pointer(&card->image,cairo_surface_destroy);
	card->image=wallpaper_prepare_pixels(bgra,w,h);
	gtk_widget_queue_draw(card->thumb);
}

static void set_on(GtkWidget **buttons,int count,int on) {
	for(int i=0;i<count;i++) analog_button_on(buttons[i],i==on);
}

void wallpaper_picker_state(const struct wallpaper_picker_state *next) {
	describing=TRUE;
	state=*next;
	set_on(sources,SOURCE_COUNT,state.source);
	set_on(fits,FIT_COUNT,state.contain?1:0);
	set_on(intervals,INTERVAL_COUNT,state.interval);
	set_on(orders,ORDER_COUNT,state.order);
	analog_button_label(video,state.video?"Video: On":"Video: Off");
	analog_button_on(video,state.video);
	analog_button_label(pause_button,state.paused?"Resume":"Pause");
	gtk_label_set_text(GTK_LABEL(meta),state.meta?state.meta:"");
	gtk_label_set_text(GTK_LABEL(message),state.message?state.message:"");
	gtk_widget_set_visible(message,state.message && *state.message);
	gtk_label_set_text(GTK_LABEL(readout),state.readout?state.readout:"");
	gtk_widget_set_visible(strip,state.source==2);
	for(guint i=0;i<cards->len;i++) {
		struct wallpaper_card *card=g_ptr_array_index(cards,i);
		gboolean selected=(int)i==state.selected;
		analog_button_on(card->button,selected);
		gtk_widget_set_opacity(card->button,!state.video && strcmp(card->kind,"MP4")==0?.48:1);
		gtk_label_set_text(GTK_LABEL(card->status),(int)i==state.current?"✓ Current":selected?"Previewing":"");
	}
	gtk_widget_set_sensitive(apply,state.can_apply);
	gtk_widget_set_opacity(apply,state.can_apply?1.:.5);
	describing=FALSE;
	gtk_widget_queue_draw(pane);
}

static void finish(gboolean commit) {
	cancel_browse();
	gtk_widget_set_visible(pane,FALSE);
	panelWallpaperClose(commit);
	// Free the thumbnails with the board.
	wallpaper_picker_reset(NULL);
	closed();
}

void wallpaper_picker_cancel(void) {
	if(wallpaper_picker_visible()) finish(FALSE);
}

static void do_apply(void) {
	if(!state.can_apply) return;
	char *error=panelWallpaperApply();
	if(error) {
		state.message=NULL;
		gtk_label_set_text(GTK_LABEL(message),error);
		gtk_widget_set_visible(message,TRUE);
		free(error);
		return;
	}
	finish(TRUE);
}

static void choice_clicked(GtkButton *button,gpointer data) {
	(void)data;
	if(describing) return;
	GtkWidget *w=GTK_WIDGET(button);
	for(int i=0;i<SOURCE_COUNT;i++) if(w==sources[i]) {panelWallpaperSource(i);return;}
	for(int i=0;i<FIT_COUNT;i++) if(w==fits[i]) {panelWallpaperFit(i);return;}
	for(int i=0;i<INTERVAL_COUNT;i++) if(w==intervals[i]) {panelWallpaperInterval(i);return;}
	for(int i=0;i<ORDER_COUNT;i++) if(w==orders[i]) {panelWallpaperOrder(i);return;}
	if(w==video) panelWallpaperVideo(!state.video);
	else if(w==prev) panelWallpaperTransport(-1);
	else if(w==pause_button) panelWallpaperTransport(0);
	else if(w==next) panelWallpaperTransport(1);
	else if(w==cancel) wallpaper_picker_cancel();
	else if(w==apply) do_apply();
	else if(w==rescan) panelWallpaperScan((char *)gtk_editable_get_text(GTK_EDITABLE(folder)));
}

static void folder_activate(GtkEntry *entry,gpointer data) {
	(void)data;
	panelWallpaperScan((char *)gtk_editable_get_text(GTK_EDITABLE(entry)));
}

static void folder_focus(GtkEventControllerFocus *focus,gpointer data) {
	(void)focus;(void)data;
	gtk_widget_queue_draw(folder_well);
}

// Browse asks the session's FileChooser portal on the private application
// bus. The Panel never builds GTK's own chooser: it has no GSettings schemas
// and would abort, and the portal's dialog is an ordinary client window.
static char *portal_address,*portal_handle;
static GDBusConnection *portal_bus;
static guint portal_signal;

void wallpaper_picker_set_bus(const char *address) {
	g_free(portal_address);
	portal_address=address && *address?g_strdup(address):NULL;
	g_clear_object(&portal_bus);
}

static void end_browse(void) {
	if(portal_signal && portal_bus) g_dbus_connection_signal_unsubscribe(portal_bus,portal_signal);
	portal_signal=0;
	g_clear_pointer(&portal_handle,g_free);
	browsing=FALSE;
}

static void cancel_browse(void) {
	if(!browsing) return;
	if(portal_bus && portal_handle)
		g_dbus_connection_call(portal_bus,"org.freedesktop.portal.Desktop",portal_handle,
			"org.freedesktop.portal.Request","Close",NULL,NULL,G_DBUS_CALL_FLAGS_NONE,-1,NULL,NULL,NULL);
	end_browse();
}

static void browse_unavailable(void) {
	end_browse();
	if(!wallpaper_picker_visible()) return;
	gtk_label_set_text(GTK_LABEL(message),"The folder chooser is unavailable. Type the folder path, then press Enter.");
	gtk_widget_set_visible(message,TRUE);
	gtk_widget_grab_focus(folder);
}

static void portal_response(GDBusConnection *bus,const char *sender,const char *path,const char *iface,
		const char *signal,GVariant *params,gpointer data) {
	(void)bus;(void)sender;(void)path;(void)iface;(void)signal;(void)data;
	guint32 response=2;
	GVariant *results=NULL;
	g_variant_get(params,"(u@a{sv})",&response,&results);
	end_browse();
	if(response==0 && wallpaper_picker_visible()) {
		const char **uris=NULL;
		char *chosen=NULL;
		if(g_variant_lookup(results,"uris","^a&s",&uris) && uris && uris[0])
			chosen=g_filename_from_uri(uris[0],NULL,NULL);
		g_free(uris);
		if(chosen) {
			gtk_editable_set_text(GTK_EDITABLE(folder),chosen);
			panelWallpaperScan(chosen);
			g_free(chosen);
		} else {
			gtk_label_set_text(GTK_LABEL(message),"Choose a local folder.");
			gtk_widget_set_visible(message,TRUE);
		}
	}
	if(results) g_variant_unref(results);
	if(wallpaper_picker_visible()) gtk_window_present(GTK_WINDOW(gtk_widget_get_root(pane)));
}

static void watch_request(const char *handle) {
	if(portal_signal) g_dbus_connection_signal_unsubscribe(portal_bus,portal_signal);
	g_free(portal_handle);
	portal_handle=g_strdup(handle);
	portal_signal=g_dbus_connection_signal_subscribe(portal_bus,"org.freedesktop.portal.Desktop",
		"org.freedesktop.portal.Request","Response",handle,NULL,
		G_DBUS_SIGNAL_FLAGS_NO_MATCH_RULE,portal_response,NULL,NULL);
}

static void open_requested(GObject *source,GAsyncResult *result,gpointer data) {
	(void)data;
	GError *error=NULL;
	GVariant *reply=g_dbus_connection_call_finish(G_DBUS_CONNECTION(source),result,&error);
	if(!reply) {
		if(browsing) browse_unavailable();
		g_clear_error(&error);
		return;
	}
	const char *handle=NULL;
	g_variant_get(reply,"(&o)",&handle);
	// Older portals may answer on another request path than the one predicted.
	if(browsing && handle && g_strcmp0(handle,portal_handle)!=0) watch_request(handle);
	g_variant_unref(reply);
}

static void browse_clicked(GtkButton *button,gpointer data) {
	(void)button;(void)data;
	if(browsing) return;
	if(!portal_bus && portal_address)
		portal_bus=g_dbus_connection_new_for_address_sync(portal_address,
			G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT|G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION,
			NULL,NULL,NULL);
	if(!portal_bus) {browse_unavailable();return;}
	browsing=TRUE;
	char *token=g_strdup_printf("mothership_wallpaper_%u",g_random_int());
	char *sender=g_strdup(g_dbus_connection_get_unique_name(portal_bus)+1);
	g_strdelimit(sender,".",'_');
	char *handle=g_strdup_printf("/org/freedesktop/portal/desktop/request/%s/%s",sender,token);
	watch_request(handle);
	GVariantBuilder options;
	g_variant_builder_init(&options,G_VARIANT_TYPE_VARDICT);
	g_variant_builder_add(&options,"{sv}","handle_token",g_variant_new_string(token));
	g_variant_builder_add(&options,"{sv}","directory",g_variant_new_boolean(TRUE));
	g_variant_builder_add(&options,"{sv}","modal",g_variant_new_boolean(FALSE));
	g_variant_builder_add(&options,"{sv}","accept_label",g_variant_new_string("Choose"));
	const char *text=gtk_editable_get_text(GTK_EDITABLE(folder));
	if(text && *text) {
		char *expanded=text[0]=='~'?g_build_filename(g_get_home_dir(),text+1,NULL):g_strdup(text);
		if(g_file_test(expanded,G_FILE_TEST_IS_DIR))
			g_variant_builder_add(&options,"{sv}","current_folder",g_variant_new_bytestring(expanded));
		g_free(expanded);
	}
	g_dbus_connection_call(portal_bus,"org.freedesktop.portal.Desktop","/org/freedesktop/portal/desktop",
		"org.freedesktop.portal.FileChooser","OpenFile",
		g_variant_new("(ssa{sv})","","Choose a wallpaper folder",&options),G_VARIANT_TYPE("(o)"),
		G_DBUS_CALL_FLAGS_NONE,-1,NULL,open_requested,NULL);
	g_free(handle);
	g_free(sender);
	g_free(token);
}

static GtkWidget *choice(const char *name,GtkWidget *row) {
	GtkWidget *button=gtk_button_new_with_label(name);
	analog_button_style(button,9,4);
	analog_button_palette(button,&colors);
	g_signal_connect(button,"clicked",G_CALLBACK(choice_clicked),NULL);
	if(row) gtk_box_append(GTK_BOX(row),button);
	return button;
}

static GtkWidget *caption(const char *text,GtkWidget *row) {
	GtkWidget *label=gtk_label_new(text);
	gtk_widget_set_valign(label,GTK_ALIGN_CENTER);
	g_ptr_array_add(captions,label);
	gtk_box_append(GTK_BOX(row),label);
	return label;
}

static GtkWidget *hbox(int spacing) {
	GtkWidget *box=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,spacing);
	gtk_widget_set_valign(box,GTK_ALIGN_CENTER);
	return box;
}

static GtkWidget *action(const char *name,const char *key,int key_width) {
	GtkWidget *button=gtk_button_new();
	GtkWidget *row=hbox(7);
	GtkWidget *label=gtk_label_new(name);
	g_ptr_array_add(labels,label);
	gtk_box_append(GTK_BOX(row),label);
	gtk_box_append(GTK_BOX(row),keycap(key,key_width));
	gtk_button_set_child(GTK_BUTTON(button),row);
	gtk_accessible_update_property(GTK_ACCESSIBLE(button),GTK_ACCESSIBLE_PROPERTY_LABEL,name,-1);
	analog_button_style(button,12,7);
	analog_button_palette(button,&colors);
	g_signal_connect(button,"clicked",G_CALLBACK(choice_clicked),NULL);
	return button;
}

static gboolean folder_has_focus(void) {
	GtkWidget *focus=gtk_root_get_focus(gtk_widget_get_root(pane));
	return focus && (focus==folder || gtk_widget_is_ancestor(focus,folder));
}

static int focused_card(void) {
	GtkWidget *focus=gtk_root_get_focus(gtk_widget_get_root(pane));
	for(guint i=0;i<cards->len;i++) {
		struct wallpaper_card *card=g_ptr_array_index(cards,i);
		if(focus && (focus==card->button || gtk_widget_is_ancestor(focus,card->button))) return (int)i;
	}
	return -1;
}

gboolean wallpaper_picker_key(guint key,GdkModifierType mods) {
	if(!wallpaper_picker_visible()) return FALSE;
	if(mods&(GDK_CONTROL_MASK|GDK_ALT_MASK|GDK_SUPER_MASK|GDK_META_MASK|GDK_HYPER_MASK)) return FALSE;
	if(key==GDK_KEY_Escape) {wallpaper_picker_cancel();return TRUE;}
	// The folder field takes B, W, A, S, D and arrows as text and caret keys.
	if(folder_has_focus()) return FALSE;
	guint lower=gdk_keyval_to_lower(key);
	if(lower==GDK_KEY_b) {wallpaper_picker_cancel();return TRUE;}
	int count=(int)cards->len,step=0;
	if(lower==GDK_KEY_a || key==GDK_KEY_Left) step=-1;
	else if(lower==GDK_KEY_d || key==GDK_KEY_Right) step=1;
	else if(lower==GDK_KEY_w || key==GDK_KEY_Up) step=-columns;
	else if(lower==GDK_KEY_s || key==GDK_KEY_Down) step=columns;
	if(step) {
		if(!count) return TRUE;
		int from=focused_card();
		if(from<0) from=state.selected>=0?state.selected:0;
		int to=from+step;
		if(step==1 || step==-1) to=(to+count)%count;
		else to=CLAMP(to,0,count-1);
		if(to!=state.selected) panelWallpaperSelect(to);
		focus_card(to);
		return TRUE;
	}
	if(key==GDK_KEY_Return || key==GDK_KEY_KP_Enter) {
		GtkWidget *focus=gtk_root_get_focus(gtk_widget_get_root(pane));
		gboolean on_control=focus && GTK_IS_BUTTON(focus) && focused_card()<0;
		if(!on_control) {do_apply();return TRUE;}
	}
	return FALSE;
}

void wallpaper_picker_init(GtkOverlay *root,void (*on_close)(void)) {
	closed=on_close;
	cards=g_ptr_array_new_with_free_func(free_card);
	labels=g_ptr_array_new();
	captions=g_ptr_array_new();
	pane=gtk_overlay_new();
	gtk_widget_set_name(pane,"wallpaper-picker");
	gtk_widget_set_halign(pane,GTK_ALIGN_CENTER);
	gtk_widget_set_valign(pane,GTK_ALIGN_END);
	gtk_widget_set_visible(pane,FALSE);
	GtkWidget *backdrop=gtk_drawing_area_new();
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(backdrop),board_face,NULL,NULL);
	gtk_widget_set_can_target(backdrop,FALSE);
	gtk_overlay_set_child(GTK_OVERLAY(pane),backdrop);

	GtkWidget *body=gtk_box_new(GTK_ORIENTATION_VERTICAL,8);
	gtk_widget_set_margin_start(body,18);gtk_widget_set_margin_end(body,18);
	gtk_widget_set_margin_top(body,15);gtk_widget_set_margin_bottom(body,13);

	GtkWidget *head=hbox(10);
	title=gtk_label_new("Wallpaper");
	gtk_label_set_xalign(GTK_LABEL(title),0);
	gtk_box_append(GTK_BOX(head),title);
	meta=gtk_label_new("");
	gtk_label_set_xalign(GTK_LABEL(meta),1);
	gtk_label_set_ellipsize(GTK_LABEL(meta),PANGO_ELLIPSIZE_MIDDLE);
	gtk_widget_set_hexpand(meta,TRUE);
	gtk_box_append(GTK_BOX(head),meta);
	gtk_box_append(GTK_BOX(body),head);

	GtkWidget *bar=hbox(4);
	caption("SOURCE",bar);
	for(int i=0;i<SOURCE_COUNT;i++) sources[i]=choice(source_names[i],bar);
	gtk_widget_set_margin_start(caption("FIT",bar),8);
	for(int i=0;i<FIT_COUNT;i++) fits[i]=choice(fit_names[i],bar);
	video=choice("Video: On",NULL);
	gtk_widget_set_hexpand(video,TRUE);
	gtk_widget_set_halign(video,GTK_ALIGN_END);
	gtk_box_append(GTK_BOX(bar),video);
	gtk_box_append(GTK_BOX(body),bar);

	GtkWidget *dir=hbox(6);
	caption("FOLDER",dir);
	GtkWidget *field=gtk_overlay_new();
	gtk_widget_set_hexpand(field,TRUE);
	folder_well=gtk_drawing_area_new();
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(folder_well),well_face,NULL,NULL);
	gtk_widget_set_can_target(folder_well,FALSE);
	gtk_overlay_set_child(GTK_OVERLAY(field),folder_well);
	folder=gtk_entry_new();
	gtk_widget_add_css_class(folder,"wallpaper-folder");
	gtk_entry_set_max_length(GTK_ENTRY(folder),4096);
	gtk_accessible_update_property(GTK_ACCESSIBLE(folder),GTK_ACCESSIBLE_PROPERTY_LABEL,"Wallpaper folder path",-1);
	g_signal_connect(folder,"activate",G_CALLBACK(folder_activate),NULL);
	GtkEventController *focus=gtk_event_controller_focus_new();
	g_signal_connect(focus,"enter",G_CALLBACK(folder_focus),NULL);
	g_signal_connect(focus,"leave",G_CALLBACK(folder_focus),NULL);
	gtk_widget_add_controller(folder,focus);
	gtk_overlay_add_overlay(GTK_OVERLAY(field),folder);
	gtk_overlay_set_measure_overlay(GTK_OVERLAY(field),folder,TRUE);
	gtk_box_append(GTK_BOX(dir),field);
	browse=gtk_button_new_with_label("Browse…");
	analog_button_style(browse,10,4);
	analog_button_palette(browse,&colors);
	g_signal_connect(browse,"clicked",G_CALLBACK(browse_clicked),NULL);
	gtk_box_append(GTK_BOX(dir),browse);
	rescan=choice("Rescan",dir);
	gtk_box_append(GTK_BOX(body),dir);

	message=gtk_label_new("");
	gtk_label_set_xalign(GTK_LABEL(message),0);
	gtk_label_set_wrap(GTK_LABEL(message),TRUE);
	gtk_widget_set_visible(message,FALSE);
	gtk_box_append(GTK_BOX(body),message);

	scroller=gtk_scrolled_window_new();
	gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroller),GTK_POLICY_NEVER,GTK_POLICY_AUTOMATIC);
	gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(scroller),TRUE);
	gtk_scrolled_window_set_max_content_height(GTK_SCROLLED_WINDOW(scroller),grid_height);
	grid=gtk_grid_new();
	gtk_grid_set_column_spacing(GTK_GRID(grid),7);
	gtk_grid_set_row_spacing(GTK_GRID(grid),7);
	gtk_grid_set_column_homogeneous(GTK_GRID(grid),TRUE);
	gtk_accessible_update_property(GTK_ACCESSIBLE(grid),GTK_ACCESSIBLE_PROPERTY_LABEL,"Folder wallpapers",-1);
	gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroller),grid);
	gtk_box_append(GTK_BOX(body),scroller);

	strip=hbox(10);
	GtkWidget *every=hbox(4);
	caption("EVERY",every);
	for(int i=0;i<INTERVAL_COUNT;i++) intervals[i]=choice(interval_names[i],every);
	gtk_box_append(GTK_BOX(strip),every);
	GtkWidget *order=hbox(4);
	caption("ORDER",order);
	for(int i=0;i<ORDER_COUNT;i++) orders[i]=choice(order_names[i],order);
	gtk_box_append(GTK_BOX(strip),order);
	GtkWidget *transport=hbox(4);
	prev=choice("⏮ Prev",transport);
	pause_button=choice("Pause",transport);
	next=choice("Next ⏭",transport);
	gtk_box_append(GTK_BOX(strip),transport);
	readout=gtk_label_new("");
	gtk_label_set_xalign(GTK_LABEL(readout),1);
	gtk_label_set_ellipsize(GTK_LABEL(readout),PANGO_ELLIPSIZE_END);
	gtk_widget_set_hexpand(readout,TRUE);
	gtk_box_append(GTK_BOX(strip),readout);
	gtk_box_append(GTK_BOX(body),strip);

	GtkWidget *rule=gtk_drawing_area_new();
	gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(rule),1);
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(rule),rule_face,NULL,NULL);
	gtk_box_append(GTK_BOX(body),rule);
	GtkWidget *footer=hbox(5);
	const char *keys[]={"W","A","S","D"};
	for(int i=0;i<4;i++) gtk_box_append(GTK_BOX(footer),keycap(keys[i],18));
	caption("Browse",footer);
	gtk_box_append(GTK_BOX(footer),keycap("Tab",28));
	caption("Controls",footer);
	gtk_box_append(GTK_BOX(footer),keycap("B",18));
	GtkWidget *close_caption=caption("Close",footer);
	gtk_widget_set_hexpand(close_caption,TRUE);
	gtk_label_set_xalign(GTK_LABEL(close_caption),0);
	cancel=action("Cancel","Esc",24);
	apply=action("Apply","↵",18);
	gtk_box_append(GTK_BOX(footer),cancel);
	gtk_box_append(GTK_BOX(footer),apply);
	gtk_box_append(GTK_BOX(body),footer);

	gtk_overlay_add_overlay(GTK_OVERLAY(pane),body);
	gtk_overlay_set_measure_overlay(GTK_OVERLAY(pane),body,TRUE);
	gtk_overlay_add_overlay(root,pane);
}

void wallpaper_picker_layout(int width,int height,int bottom) {
	if(!pane) return;
	gboolean compact=width<900 || height<700;
	int board=CLAMP(width-24,1,compact?560:656);
	gtk_widget_set_size_request(pane,board,-1);
	gtk_widget_set_margin_bottom(pane,bottom);
	int next_columns=compact?3:4;
	card_width=MAX(80,(board-36-7*(next_columns-1))/next_columns);
	// The board must clear the fleet frame top; the grid gives up rows first.
	grid_height=CLAMP(height-bottom-300,72,compact?136:184);
	gtk_scrolled_window_set_max_content_height(GTK_SCROLLED_WINDOW(scroller),grid_height);
	columns=next_columns;
	place_cards();
}

static void apply_type(void) {
	label_type(title,display_font,23,colors.text,PANGO_WEIGHT_NORMAL);
	label_type(meta,ui_font,11,muted(),PANGO_WEIGHT_NORMAL);
	label_type(message,ui_font,12,colors.accent,PANGO_WEIGHT_SEMIBOLD);
	label_type(readout,ui_font,11,muted(),PANGO_WEIGHT_NORMAL);
	for(guint i=0;i<captions->len;i++)
		label_type(g_ptr_array_index(captions,i),ui_font,11,muted(),PANGO_WEIGHT_NORMAL);
	for(guint i=0;i<labels->len;i++)
		label_type(g_ptr_array_index(labels,i),ui_font,13,colors.text,PANGO_WEIGHT_SEMIBOLD);
	GtkWidget *apply_label=gtk_widget_get_first_child(gtk_button_get_child(GTK_BUTTON(apply)));
	label_type(apply_label,ui_font,13,colors.focus,PANGO_WEIGHT_SEMIBOLD);
}

gboolean wallpaper_picker_open(void) {
	if(!pane || wallpaper_picker_visible()) return FALSE;
	colors=shell;
	g_free(ui_font);g_free(display_font);
	ui_font=g_strdup(shell_ui_font);
	display_font=g_strdup(shell_display_font);
	apply_type();
	wallpaper_picker_reset(NULL);
	gtk_widget_set_visible(message,FALSE);
	panelWallpaperOpen();
	place_cards();
	gtk_widget_set_visible(pane,TRUE);
	if(state.selected>=0) focus_card(state.selected);
	else if(cards->len) focus_card(0);
	else gtk_widget_grab_focus(folder);
	return TRUE;
}
