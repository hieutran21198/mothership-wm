//go:build linux && cgo && panel

#include "system-tray.h"
#include "shell-paint.h"
#include <string.h>

#define DESK "org.mothership.SystemTray1"
#define PATH "/org/mothership/SystemTray"
#define CALL_TIMEOUT 1900

static GtkWidget *pane,*icons,*item_rows,*menu_scroll,*menu_rows,*status,*heading,*back;
static GtkWidget *map_strip,*map_body,*map_button,*map_count,*map_ink,*map_icons,*map_chevron;
static GDBusConnection *bus;
static GCancellable *calls;
static GVariant *entries;
static void (*updated)(void);
static gboolean (*open_panel)(void);
static char *menu_item,*strip_return_id;
static gboolean fetching,fetch_again,choose_pending,open_pending,return_to_row_menu,strip_attention;
static guint service_watch,changes;
static int viewport_height,menu_focus_id;
static struct map_frame_box map_box,map_frame;
static enum map_tray_corner map_corner=MAP_TRAY_HIDDEN;
static gboolean map_motion;
static gint64 attention_start;
static guint attention_tick;
static guint action_serial;
struct menu_page {int id;char *title;};
static GArray *pages;
// Item ID to registering process (0 when desktopd could not tell). An ID
// never changes process, so only unseen IDs are asked for again.
static GHashTable *item_pids;
static gboolean pids_fetching,pids_again;

extern void panelTrayAttention(int *pids,int count);

static void render(void);
static void focus_first(void);
static void menu_fetch(gboolean prepare,int focus_id);
static GtkWidget *item_button(const char *id,const char *title,gboolean attention,gboolean menu_only,gboolean context);

GtkWidget *system_tray_map_button(void) {return map_button;}
GtkWidget *system_tray_strip(void) {return map_strip;}

static GtkWidget *strip_item(const char *id) {
	for(GtkWidget *w=gtk_widget_get_first_child(map_icons);w;w=gtk_widget_get_next_sibling(w))
		if(g_strcmp0(id,g_object_get_data(G_OBJECT(w),"tray-id"))==0) return w;
	return map_button;
}

void system_tray_restore_focus(void) {
	GtkWidget *target=strip_return_id?strip_item(strip_return_id):map_button;
	if(gtk_widget_get_mapped(target))gtk_widget_grab_focus(target);
}

static void clear_box(GtkWidget *box) {
	GtkWidget *child;
	while((child=gtk_widget_get_first_child(box)))gtk_box_remove(GTK_BOX(box),child);
}

static void clear_menu(void) {
	++action_serial;
	choose_pending=FALSE;
	open_pending=FALSE;
	g_clear_pointer(&menu_item,g_free);
	g_array_set_size(pages,0);
	return_to_row_menu=FALSE;
	gtk_widget_set_visible(back,FALSE);
	gtk_label_set_text(GTK_LABEL(heading),"System Tray");
	gtk_widget_remove_css_class(pane,"system-tray-app-menu");
	gtk_widget_set_visible(icons,TRUE);
	gtk_widget_set_visible(menu_scroll,FALSE);
	gtk_widget_set_visible(status,FALSE);
}

static void show_error(const char *detail) {
	gtk_label_set_text(GTK_LABEL(status),detail);
	gtk_widget_set_visible(status,TRUE);
}

gboolean system_tray_has_items(void) {return entries && g_variant_n_children(entries)>0;}
GtkWidget *system_tray_widget(void) {return pane;}

gboolean system_tray_close(void) {
	if(!pane || !gtk_widget_get_visible(pane)) {
		if(open_pending) {++action_serial;open_pending=FALSE;}
		return FALSE;
	}
	clear_menu();
	gtk_accessible_update_state(GTK_ACCESSIBLE(map_button),GTK_ACCESSIBLE_STATE_EXPANDED,FALSE,-1);
	gtk_widget_unset_state_flags(map_button,GTK_STATE_FLAG_CHECKED);
	gtk_widget_set_visible(pane,FALSE);
	gtk_widget_remove_css_class(pane,"system-tray-enter-down");
	gtk_widget_remove_css_class(pane,"system-tray-enter-up");
	gtk_widget_queue_draw(map_ink);
	gtk_widget_queue_draw(map_chevron);
	updated();
	return TRUE;
}

gboolean system_tray_open(void) {
	if(!system_tray_has_items() || !gtk_widget_get_mapped(map_button) ||
			!gtk_widget_is_sensitive(map_button) || gtk_widget_get_visible(pane))return FALSE;
	gtk_accessible_update_state(GTK_ACCESSIBLE(map_button),GTK_ACCESSIBLE_STATE_EXPANDED,TRUE,-1);
	gtk_widget_set_state_flags(map_button,GTK_STATE_FLAG_CHECKED,FALSE);
	g_clear_pointer(&strip_return_id,g_free);
	clear_menu();
	if(map_motion)
		gtk_widget_add_css_class(pane,map_tray_bottom(map_corner)?"system-tray-enter-up":"system-tray-enter-down");
	gtk_widget_set_visible(pane,TRUE);
	render();
	focus_first();
	gtk_widget_queue_draw(map_ink);
	gtk_widget_queue_draw(map_chevron);
	updated();
	return TRUE;
}

static void position(void) {
	enum {PANEL_WIDTH=310,PANEL_GAP=8,PANEL_HEADER_SPACE=63,PANEL_MAX_ROWS_HEIGHT=223};
	struct map_frame_box opening=map_frame_opening(map_frame,map_frame_bands(shell.machined,map_corner));
	int left=ceil(opening.x)+PANEL_GAP,right=floor(opening.x+opening.width)-PANEL_GAP;
	int top=ceil(opening.y)+PANEL_GAP,bottom=floor(opening.y+opening.height)-PANEL_GAP;
	gboolean below=!map_tray_bottom(map_corner);
	if(below)top=MAX(top,(int)(map_box.y+map_box.height)+PANEL_GAP);
	else bottom=MIN(bottom,(int)map_box.y-PANEL_GAP);
	int width=MIN(PANEL_WIDTH,MAX(1,right-left));
	int height=CLAMP(bottom-top-PANEL_HEADER_SPACE,1,PANEL_MAX_ROWS_HEIGHT);
	gtk_widget_set_size_request(pane,width,-1);
	gtk_scrolled_window_set_max_content_height(GTK_SCROLLED_WINDOW(icons),height);
	gtk_scrolled_window_set_max_content_height(GTK_SCROLLED_WINDOW(menu_scroll),height);
	gtk_widget_set_valign(pane,below?GTK_ALIGN_START:GTK_ALIGN_END);
	gtk_widget_set_margin_start(pane,map_tray_left(map_corner)?left:right-width);
	gtk_widget_set_margin_top(pane,below?top:0);
	gtk_widget_set_margin_bottom(pane,below?0:viewport_height-bottom);
}
void system_tray_place(int height,struct map_frame_box frame,
		enum map_tray_corner corner,gboolean motion) {
	viewport_height=height;
	gboolean changed=map_corner!=corner;
	map_corner=corner;
	map_frame=frame;
	map_box=map_tray_box(frame,corner);
	if(map_motion && !motion) {
		gtk_widget_remove_css_class(pane,"system-tray-enter-down");
		gtk_widget_remove_css_class(pane,"system-tray-enter-up");
		if(attention_tick) gtk_widget_remove_tick_callback(map_strip,attention_tick);
		attention_tick=0;
		attention_start=0;
		gtk_widget_queue_draw(map_ink);
	}
	map_motion=motion;
	gtk_widget_set_visible(map_strip,map_box.width>0);
	if(map_box.width<=0) return;
	gtk_widget_set_margin_start(map_strip,(int)map_box.x);
	gtk_widget_set_margin_top(map_strip,(int)map_box.y);
	gtk_widget_set_size_request(map_strip,(int)map_box.width,MAP_TRAY_HEIGHT);
	gtk_widget_set_margin_start(map_body,map_tray_left(corner)?5:MAP_TRAY_HEIGHT+1);
	gtk_widget_set_margin_end(map_body,map_tray_left(corner)?MAP_TRAY_HEIGHT+1:5);
	if(changed) {
		gtk_box_reorder_child_after(GTK_BOX(map_body),map_button,map_tray_left(corner)?NULL:map_icons);
		if(map_tray_left(corner))gtk_widget_add_css_class(map_strip,"system-tray-left");
		else gtk_widget_remove_css_class(map_strip,"system-tray-left");
		gtk_widget_queue_draw(map_ink);
		gtk_widget_queue_draw(map_chevron);
	}
	position();
}

static void request(const char *method,GVariant *params,const GVariantType *type,GAsyncReadyCallback done,gpointer data) {
	g_dbus_connection_call(bus,DESK,PATH,DESK,method,params,type,G_DBUS_CALL_FLAGS_NO_AUTO_START,CALL_TIMEOUT,calls,done,data);
}

static GtkWidget *item_icon(const char *icon,int w,int h,GVariant *pixels,int size) {
	GtkIconTheme *theme=gtk_icon_theme_get_for_display(gtk_widget_get_display(pane));
	GtkWidget *image=NULL;
	if(*icon && gtk_icon_theme_has_icon(theme,icon))image=gtk_image_new_from_icon_name(icon);
	if(!image && w>0 && h>0 && w<=128 && h<=128) {
		g_autoptr(GBytes) bytes=g_variant_get_data_as_bytes(pixels);
		if(g_bytes_get_size(bytes)==(gsize)(4*w*h)){
			g_autoptr(GdkPixbuf) src=gdk_pixbuf_new_from_bytes(bytes,GDK_COLORSPACE_RGB,TRUE,8,w,h,w*4);
			// GtkImage pixel-size only constrains named icons, not textures.
			int longest=MAX(w,h);
			int fit_w=MAX(1,(w*size+longest/2)/longest);
			int fit_h=MAX(1,(h*size+longest/2)/longest);
			g_autoptr(GdkPixbuf) fitted=gdk_pixbuf_scale_simple(src,fit_w,fit_h,GDK_INTERP_BILINEAR);
			g_autoptr(GdkTexture) texture=gdk_texture_new_for_pixbuf(fitted);
			image=gtk_image_new_from_paintable(GDK_PAINTABLE(texture));
		}
	}
	if(!image)image=gtk_image_new_from_icon_name("application-x-executable-symbolic");
	gtk_image_set_pixel_size(GTK_IMAGE(image),size);
	return image;
}

static void draw_strip(GtkDrawingArea *area,cairo_t *cr,int width,int height,gpointer unused) {
	(void)area;(void)unused;
	struct shell_point outline[6];
	map_tray_profile(outline,(struct map_frame_box){0,0,width,height},map_corner);
	shell_contour(cr,outline,6,0);
	shell_ink(cr,shell.edge,1);
	cairo_fill(cr);
	shell_contour(cr,outline,6,1);
	cairo_pattern_t *face=cairo_pattern_create_linear(0,0,0,height);
	shell_stop(face,0,shell_mix(shell.glass,shell.header,.32),1);
	shell_stop(face,1,shell.well,1);
	cairo_set_source(cr,face);
	cairo_fill_preserve(cr);
	cairo_pattern_destroy(face);
	if(attention_start) {
		cairo_clip(cr);
		double progress=(gdk_frame_clock_get_frame_time(gtk_widget_get_frame_clock(map_strip))-attention_start)/470000.;
		double x=-42+(width+42)*progress;
		cairo_pattern_t *sweep=cairo_pattern_create_linear(x,0,x+42,0);
		shell_stop(sweep,0,shell.accent,0);
		shell_stop(sweep,1,shell.accent,.93*CLAMP((1-progress)*4,0,1));
		cairo_set_source(cr,sweep);
		cairo_rectangle(cr,x,1,42,2);
		cairo_fill(cr);
		cairo_pattern_destroy(sweep);
	}
}

static void draw_panel(GtkDrawingArea *area,cairo_t *cr,int w,int h,gpointer unused) {
	(void)area;(void)unused;
	struct shell_point outline[8];
	shell_octagon(outline,.5,.5,w-1,h-1,8);
	shell_contour(cr,outline,8,0);
	cairo_pattern_t *face=cairo_pattern_create_linear(0,0,w*.65,h);
	shell_stop(face,0,shell_mix(shell.glass,shell.header,.14),1);
	shell_stop(face,1,shell_mix(shell.well,shell.glass,.24),1);
	cairo_set_source(cr,face);
	cairo_fill_preserve(cr);
	cairo_pattern_destroy(face);
	shell_ink(cr,shell.edge,.7);
	cairo_set_line_width(cr,1);
	cairo_stroke(cr);
}

static void draw_attention(GtkDrawingArea *area,cairo_t *cr,int w,int h,gpointer unused) {
	(void)area;(void)unused;
	double size=MIN(w,h);
	cairo_translate(cr,(w-size)*.5,(h-size)*.5);
	cairo_scale(cr,size/16.,size/16.);
	cairo_move_to(cr,8,2);
	cairo_line_to(cr,14.4,13.5);
	cairo_line_to(cr,1.6,13.5);
	cairo_close_path(cr);
	cairo_move_to(cr,8,6.1);
	cairo_line_to(cr,8,9.5);
	cairo_move_to(cr,8,11.4);
	cairo_line_to(cr,8,11.6);
	shell_ink(cr,shell.accent,1);
	cairo_set_line_join(cr,CAIRO_LINE_JOIN_ROUND);
	cairo_set_line_cap(cr,CAIRO_LINE_CAP_ROUND);
	cairo_set_line_width(cr,1.2);
	cairo_stroke(cr);
}

static GtkWidget *attention_mark(int size) {
	GtkWidget *mark=gtk_drawing_area_new();
	gtk_widget_set_size_request(mark,size,size);
	gtk_widget_set_can_target(mark,FALSE);
	gtk_widget_set_valign(mark,GTK_ALIGN_CENTER);
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(mark),draw_attention,NULL,NULL);
	return mark;
}

static void draw_chevron(GtkDrawingArea *area,cairo_t *cr,int w,int h,gpointer unused) {
	(void)area;(void)unused;
	double x=w*.5,y=h*.5;
	double sign=map_tray_bottom(map_corner)==gtk_widget_get_visible(pane)?1:-1;
	cairo_move_to(cr,x-3.5,y-1.75*sign);
	cairo_line_to(cr,x,y+1.75*sign);
	cairo_line_to(cr,x+3.5,y-1.75*sign);
	shell_ink(cr,gtk_widget_get_visible(pane)?shell.focus:strip_attention?shell.accent:shell.text,1);
	cairo_set_line_width(cr,1);
	cairo_stroke(cr);
}

void system_tray_map_region(cairo_region_t *region,GtkWidget *root) {
	graphene_rect_t bounds;
	if(!map_strip || !gtk_widget_get_mapped(map_strip) || !gtk_widget_is_sensitive(map_strip) ||
			!gtk_widget_compute_bounds(map_strip,root,&bounds)) return;
	int width=(int)bounds.size.width,height=(int)bounds.size.height;
	for(int row=0;row<height;row++) {
		int cut=map_tray_bottom(map_corner)?height-row-1:row;
		cairo_rectangle_int_t strip={(int)bounds.origin.x+(map_tray_left(map_corner)?0:cut),
			(int)bounds.origin.y+row,width-cut,1};
		// Trim the small exposed corner as well as the long shoulder.
		int tip=MAX(0,MAP_TRAY_TIP-MIN(row,height-row-1));
		if(map_tray_left(map_corner)) strip.x+=tip;
		strip.width-=tip;
		if(strip.width>0) cairo_region_union_rectangle(region,&strip);
	}
}

static gboolean pulse_strip(GtkWidget *widget,GdkFrameClock *clock,gpointer data) {
	(void)data;
	gint64 now=gdk_frame_clock_get_frame_time(clock);
	if(!attention_start) attention_start=now;
	gboolean running=gtk_widget_get_mapped(widget) && map_motion && now-attention_start<470000;
	if(!running) {
		attention_tick=0;
		attention_start=0;
	}
	gtk_widget_queue_draw(map_ink);
	return running;
}

static gboolean item_was_attention(GVariant *previous,const char *id) {
	if(!previous) return FALSE;
	for(gsize i=0;i<g_variant_n_children(previous);i++) {
		g_autoptr(GVariant) row=g_variant_get_child_value(previous,i);
		const char *old_id,*level;
		g_variant_get_child(row,0,"&s",&old_id);
		if(!g_str_equal(id,old_id)) continue;
		g_variant_get_child(row,3,"&s",&level);
		return g_str_equal(level,"NeedsAttention");
	}
	return FALSE;
}

static void render_strip(GVariant *previous) {
	GtkRoot *root=gtk_widget_get_root(map_strip);
	GtkWidget *focused=root?gtk_root_get_focus(root):NULL;
	g_autofree char *focused_id=focused && gtk_widget_is_ancestor(focused,map_icons)?
		g_strdup(g_object_get_data(G_OBJECT(focused),"tray-id")):NULL;
	clear_box(map_icons);
	gsize count=entries?g_variant_n_children(entries):0;
	gsize slots[2],used=0,attention=0,visible_attention=0;
	gboolean raised=FALSE;
	for(gsize i=0;i<count;i++) {
		g_autoptr(GVariant) row=g_variant_get_child_value(entries,i);
		const char *id,*level;
		g_variant_get_child(row,0,"&s",&id);
		g_variant_get_child(row,3,"&s",&level);
		if(!g_str_equal(level,"NeedsAttention")) continue;
		attention++;
		raised|=!item_was_attention(previous,id);
		if(used<2) slots[used++]=i;
	}
	for(gsize i=0;used<2 && i<count;i++) {
		if(used==0 || slots[0]!=i) slots[used++]=i;
	}
	// Select priority items before arranging the chosen slots in app order.
	if(used==2 && slots[0]>slots[1]) {
		gsize swap=slots[0];slots[0]=slots[1];slots[1]=swap;
	}
	for(gsize i=0;i<used;i++) {
		g_autoptr(GVariant) row=g_variant_get_child_value(entries,slots[i]);
		const char *id,*title,*icon,*level;
		gboolean menu_only;
		int w,h;
		g_autoptr(GVariant) pixels=NULL;
		g_variant_get(row,"(&s&s&s&sbii@ay)",&id,&title,&icon,&level,&menu_only,&w,&h,&pixels);
		gboolean flagged=g_str_equal(level,"NeedsAttention");
		GtkWidget *button=item_button(id,title,flagged,menu_only,FALSE);
		gtk_widget_add_css_class(button,"system-tray-slot");
		gtk_widget_set_focus_on_click(button,FALSE);
		GtkWidget *cell=gtk_overlay_new();
		GtkWidget *image=item_icon(icon,w,h,pixels,16);
		gtk_widget_set_halign(image,GTK_ALIGN_CENTER);
		gtk_widget_set_valign(image,GTK_ALIGN_CENTER);
		gtk_overlay_set_child(GTK_OVERLAY(cell),image);
		if(flagged) {
			visible_attention++;
			gtk_widget_add_css_class(button,"system-tray-attention");
			GtkWidget *mark=attention_mark(10);
			gtk_widget_set_halign(mark,GTK_ALIGN_END);
			gtk_widget_set_valign(mark,GTK_ALIGN_START);
			gtk_widget_set_margin_end(mark,1);
			gtk_overlay_add_overlay(GTK_OVERLAY(cell),mark);
		}
		gtk_button_set_child(GTK_BUTTON(button),cell);
		gtk_box_append(GTK_BOX(map_icons),button);
	}
	gsize overflow=count-used;
	g_autofree char *badge=g_strdup_printf("+%zu",overflow);
	gtk_label_set_text(GTK_LABEL(map_count),badge);
	gtk_widget_set_visible(map_count,overflow>0);
	strip_attention=attention>visible_attention;
	if(strip_attention)gtk_widget_add_css_class(map_button,"system-tray-attention");
	else gtk_widget_remove_css_class(map_button,"system-tray-attention");
	gtk_widget_queue_draw(map_chevron);
	g_autofree char *description=strip_attention?
		g_strdup_printf("%zu more applications, %zu need attention",overflow,attention-visible_attention):
		overflow?g_strdup_printf("%zu more applications",overflow):NULL;
	gtk_accessible_update_property(GTK_ACCESSIBLE(map_button),GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,description,-1);
	if(focused_id && count)gtk_widget_grab_focus(strip_item(focused_id));
	if(raised && map_motion && gtk_widget_get_mapped(map_strip)) {
		attention_start=0;
		if(!attention_tick) attention_tick=gtk_widget_add_tick_callback(map_strip,pulse_strip,NULL,NULL);
	}
}

static void choose_done(GObject *b,GAsyncResult *result,gpointer data) {
	guint serial=GPOINTER_TO_UINT(data);
	g_autoptr(GVariant) reply=g_dbus_connection_call_finish(G_DBUS_CONNECTION(b),result,NULL);
	if(serial!=action_serial || !gtk_widget_get_visible(pane))return;
	choose_pending=FALSE;
	if(reply)system_tray_close();
	else show_error("The application did not accept the menu action.");
}

static char *item_title(const char *search) {
	if(!entries)return NULL;
	for(gsize i=0;i<g_variant_n_children(entries);i++) {
		g_autoptr(GVariant) row=g_variant_get_child_value(entries,i);
		const char *id,*title;
		g_variant_get_child(row,0,"&s",&id);
		g_variant_get_child(row,1,"&s",&title);
		if(g_str_equal(id,search))return g_strdup(title);
	}
	return NULL;
}

static GtkWidget *row_button(GtkWidget *row,gboolean context) {
	return g_object_get_data(G_OBJECT(row),context?"tray-menu":"tray-action");
}

static void restore_row(const char *id,gboolean context) {
	for(GtkWidget *row=gtk_widget_get_first_child(item_rows);row;row=gtk_widget_get_next_sibling(row)) {
		GtkWidget *action=row_button(row,FALSE);
		if(g_strcmp0(id,g_object_get_data(G_OBJECT(action),"tray-id"))!=0)continue;
		GtkWidget *target=row_button(row,context);
		gtk_widget_grab_focus(target?target:action);
		return;
	}
	focus_first();
}

static void page_clear(gpointer data) {
	g_free(((struct menu_page *)data)->title);
}

static void menu_back(GtkButton *button,gpointer data) {
	(void)button;(void)data;
	if(!menu_item || choose_pending)return;
	if(pages->len) {
		int id=g_array_index(pages,struct menu_page,pages->len-1).id;
		g_array_set_size(pages,pages->len-1);
		menu_fetch(TRUE,id);
	} else {
		g_autofree char *id=g_strdup(menu_item);
		gboolean context=return_to_row_menu;
		clear_menu();
		restore_row(id,context);
		updated();
	}
}

struct menu_button {int id;gboolean child;char *title;};
static void menu_action_free(gpointer data) {
	struct menu_button *info=data;
	g_free(info->title);
	g_free(info);
}

static void menu_click(GtkButton *button,gpointer data) {
	(void)button;
	struct menu_button *info=data;
	if(!menu_item || !bus || choose_pending)return;
	if(info->child) {
		struct menu_page page={info->id,g_strdup(info->title)};
		g_array_append_val(pages,page);
		menu_fetch(TRUE,-1);
	} else {
		choose_pending=TRUE;
		guint stamp=(guint)(g_get_monotonic_time()/1000);
		request("Choose",g_variant_new("(siu)",menu_item,info->id,stamp),G_VARIANT_TYPE_UNIT,choose_done,GUINT_TO_POINTER(++action_serial));
	}
}

static GtkWidget *menu_button(const char *title,int id,gboolean child,gboolean enabled,const char *check) {
	GtkWidget *button=gtk_button_new();
	gtk_widget_add_css_class(button,"system-tray-action");
	gtk_widget_add_css_class(button,"system-tray-menu-entry");
	gtk_widget_set_sensitive(button,enabled);
	GtkWidget *line=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8);
	GtkWidget *mark=gtk_label_new(check);
	gtk_widget_set_size_request(mark,16,-1);
	gtk_widget_add_css_class(mark,"system-tray-check");
	gtk_box_append(GTK_BOX(line),mark);
	GtkWidget *label=gtk_label_new_with_mnemonic(title);
	gtk_label_set_mnemonic_widget(GTK_LABEL(label),button);
	gtk_label_set_xalign(GTK_LABEL(label),0);
	gtk_label_set_ellipsize(GTK_LABEL(label),PANGO_ELLIPSIZE_END);
	gtk_widget_set_hexpand(label,TRUE);
	gtk_box_append(GTK_BOX(line),label);
	if(child)gtk_box_append(GTK_BOX(line),gtk_image_new_from_icon_name("go-next-symbolic"));
	gtk_button_set_child(GTK_BUTTON(button),line);
	struct menu_button *info=g_new(struct menu_button,1);
	*info=(struct menu_button){id,child,g_strdup(gtk_label_get_text(GTK_LABEL(label)))};
	g_object_set_data_full(G_OBJECT(button),"menu-action",info,menu_action_free);
	g_signal_connect(button,"clicked",G_CALLBACK(menu_click),info);
	return button;
}

static void menu_loaded(GObject *b,GAsyncResult *result,gpointer data) {
	guint serial=GPOINTER_TO_UINT(data);
	g_autoptr(GVariant) reply=g_dbus_connection_call_finish(G_DBUS_CONNECTION(b),result,NULL);
	if(serial!=action_serial || !menu_item || !gtk_widget_get_visible(pane))return;
	clear_box(menu_rows);
	gtk_widget_set_visible(status,FALSE);
	if(!reply) {
		show_error("This app’s menu is unavailable.");
		gtk_widget_grab_focus(back);
		updated();
		return;
	}
	g_autoptr(GVariant) list=g_variant_get_child_value(reply,0);
	GVariantIter iter;
	int id,state;gboolean enabled,child;
	const char *label,*type;
	g_variant_iter_init(&iter,list);
	GtkWidget *target=NULL,*first=NULL;
	int count=0;
	while(g_variant_iter_next(&iter,"(i&sbb&si)",&id,&label,&enabled,&child,&type,&state)){
		if(g_str_equal(type,"separator")){
			gtk_box_append(GTK_BOX(menu_rows),gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
			continue;
		}
		const char *check=g_str_equal(type,"checkmark")?(state==1?"✓":"□"):
			g_str_equal(type,"radio")?(state==1?"●":"○"):"";
		GtkWidget *button=menu_button(*label?label:"Menu item",id,child,enabled,check);
		gtk_box_append(GTK_BOX(menu_rows),button);
		if(enabled && !first)first=button;
		if(enabled && id==menu_focus_id)target=button;
		count++;
	}
	if(count==0)show_error("No actions from this application.");
	// -2 means Back already had focus during a live menu refresh.
	gtk_widget_grab_focus(target?target:menu_focus_id!=-2 && first?first:back);
	updated();
}

static void menu_fetch(gboolean prepare,int focus_id) {
	if(!bus || !menu_item)return;
	struct menu_page *page=pages->len?&g_array_index(pages,struct menu_page,pages->len-1):NULL;
	g_autofree char *title=page?NULL:item_title(menu_item);
	gtk_label_set_text(GTK_LABEL(heading),page?page->title:title?title:"System Tray");
	gtk_widget_set_visible(back,TRUE);
	gtk_widget_set_visible(icons,FALSE);
	gtk_widget_set_visible(menu_scroll,TRUE);
	gtk_widget_add_css_class(pane,"system-tray-app-menu");
	if(prepare) {
		clear_box(menu_rows);
		gtk_widget_grab_focus(back);
		show_error("Loading menu…");
	}
	menu_focus_id=focus_id;
	request("GetMenu",g_variant_new("(sib)",menu_item,page?page->id:0,prepare),G_VARIANT_TYPE("(a(isbbsi))"),
		menu_loaded,GUINT_TO_POINTER(++action_serial));
	updated();
}

struct open_result {char *id;guint serial;gboolean from_strip,row_menu;};
static void item_opened(GObject *b,GAsyncResult *result,gpointer data) {
	struct open_result *op=data;
	g_autoptr(GVariant) reply=g_dbus_connection_call_finish(G_DBUS_CONNECTION(b),result,NULL);
	if(op->serial==action_serial)open_pending=FALSE;
	g_autofree char *title=op->serial==action_serial?item_title(op->id):NULL;
	if(title && gtk_widget_get_mapped(map_strip) && gtk_widget_is_sensitive(map_strip)) {
		gboolean wants_menu=FALSE;
		if(reply)g_variant_get(reply,"(b)",&wants_menu);
		if(!gtk_widget_get_visible(pane) && (!reply || wants_menu))open_panel();
		if(gtk_widget_get_visible(pane)) {
			if(op->from_strip) {
				g_free(strip_return_id);
				strip_return_id=g_strdup(op->id);
			}
			if(!reply) {
				show_error("The application did not respond.");
				updated();
			} else if(wants_menu) {
				clear_menu();
				menu_item=g_steal_pointer(&op->id);
				return_to_row_menu=op->row_menu;
				menu_fetch(TRUE,-1);
			} else system_tray_close();
		}
	}
	g_free(op->id);
	g_free(op);
}

static void open_item(GtkWidget *button,gboolean context) {
	const char *id=g_object_get_data(G_OBJECT(button),"tray-id");
	if(!id || !bus || choose_pending)return;
	struct open_result *op=g_new0(struct open_result,1);
	op->id=g_strdup(id);
	op->serial=++action_serial;
	open_pending=TRUE;
	op->from_strip=gtk_widget_is_ancestor(button,map_strip);
	op->row_menu=GPOINTER_TO_INT(g_object_get_data(G_OBJECT(button),"tray-context"));
	graphene_rect_t pos=GRAPHENE_RECT_INIT(0,0,0,0);
	GtkRoot *root=gtk_widget_get_root(button);
	gboolean have_pos=root && gtk_widget_compute_bounds(button,GTK_WIDGET(root),&pos);
	int x=have_pos?(int)(pos.origin.x+pos.size.width/2):0;
	int y=have_pos?(int)(pos.origin.y+pos.size.height/2):0;
	request("Open",g_variant_new("(sbii)",id,context || op->row_menu,x,y),G_VARIANT_TYPE("(b)"),item_opened,op);
}
static void item_click(GtkButton *button,gpointer data) {(void)data;open_item(GTK_WIDGET(button),FALSE);}
static void item_right(GtkGestureClick *click,int count,double x,double y,gpointer data) {
	(void)count;(void)x;(void)y;(void)data;
	gtk_gesture_set_state(GTK_GESTURE(click),GTK_EVENT_SEQUENCE_CLAIMED);
	open_item(gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(click)),TRUE);
}
static gboolean item_key(GtkEventControllerKey *keys,guint key,guint code,GdkModifierType mods,gpointer data) {
	(void)code;(void)data;
	if(key!=GDK_KEY_Menu && !(key==GDK_KEY_F10 && (mods&GDK_SHIFT_MASK)))return FALSE;
	open_item(gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(keys)),TRUE);
	return TRUE;
}

static void focus_first(void) {
	GtkWidget *first=gtk_widget_get_first_child(item_rows);
	if(first)gtk_widget_grab_focus(row_button(first,FALSE));
}

static GtkWidget *item_button(const char *id,const char *title,gboolean attention,gboolean menu_only,gboolean context) {
	GtkWidget *button=gtk_button_new();
	gtk_widget_add_css_class(button,"system-tray-action");
	const char *action=context || menu_only?"Menu for":"Activate";
	g_autofree char *name=g_strdup_printf("%s %s",action,title);
	gtk_accessible_update_property(GTK_ACCESSIBLE(button),GTK_ACCESSIBLE_PROPERTY_LABEL,name,
		GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,attention?"Application needs attention":NULL,-1);
	g_object_set_data_full(G_OBJECT(button),"tray-id",g_strdup(id),g_free);
	g_object_set_data(G_OBJECT(button),"tray-context",GINT_TO_POINTER(context));
	g_signal_connect(button,"clicked",G_CALLBACK(item_click),NULL);
	GtkGesture *right=gtk_gesture_click_new();
	gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(right),GDK_BUTTON_SECONDARY);
	g_signal_connect(right,"released",G_CALLBACK(item_right),NULL);
	gtk_widget_add_controller(button,GTK_EVENT_CONTROLLER(right));
	GtkEventController *keys=gtk_event_controller_key_new();
	g_signal_connect(keys,"key-pressed",G_CALLBACK(item_key),NULL);
	gtk_widget_add_controller(button,keys);
	return button;
}

static GtkWidget *home_item(const char *id,const char *title,GtkWidget *image,gboolean attention,gboolean menu_only) {
	GtkWidget *row=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,4);
	gtk_widget_add_css_class(row,"system-tray-row");
	GtkWidget *button=item_button(id,title,attention,menu_only,FALSE);
	gtk_widget_add_css_class(button,"system-tray-row-action");
	gtk_widget_set_hexpand(button,TRUE);
	GtkWidget *line=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8);
	gtk_widget_set_size_request(image,20,-1);
	gtk_box_append(GTK_BOX(line),image);
	GtkWidget *label=gtk_label_new(title);
	gtk_label_set_xalign(GTK_LABEL(label),0);
	gtk_label_set_ellipsize(GTK_LABEL(label),PANGO_ELLIPSIZE_END);
	gtk_widget_set_hexpand(label,TRUE);
	gtk_box_append(GTK_BOX(line),label);
	if(attention)gtk_box_append(GTK_BOX(line),attention_mark(15));
	if(menu_only) {
		GtkWidget *arrow=gtk_image_new_from_icon_name("go-next-symbolic");
		gtk_image_set_pixel_size(GTK_IMAGE(arrow),12);
		gtk_box_append(GTK_BOX(line),arrow);
	}
	gtk_button_set_child(GTK_BUTTON(button),line);
	gtk_box_append(GTK_BOX(row),button);
	g_object_set_data(G_OBJECT(row),"tray-action",button);
	if(!menu_only) {
		GtkWidget *menu=item_button(id,title,FALSE,FALSE,TRUE);
		gtk_widget_set_size_request(menu,32,-1);
		gtk_button_set_label(GTK_BUTTON(menu),"⋯");
		gtk_box_append(GTK_BOX(row),menu);
		g_object_set_data(G_OBJECT(row),"tray-menu",menu);
	}
	return row;
}

static void render(void) {
	if(!pane || !gtk_widget_get_visible(pane))return;
	GtkRoot *root=gtk_widget_get_root(pane);
	GtkWidget *focused=root?gtk_root_get_focus(root):NULL;
	g_autofree char *last_focus=focused && gtk_widget_is_ancestor(focused,item_rows)?
		g_strdup(g_object_get_data(G_OBJECT(focused),"tray-id")):NULL;
	gboolean context=last_focus && GPOINTER_TO_INT(g_object_get_data(G_OBJECT(focused),"tray-context"));
	clear_box(item_rows);
	if(!entries)return;
	GVariantIter iter;
	g_variant_iter_init(&iter,entries);
	const char *id,*title,*icon,*level;
	gboolean menu_only,menu_still_present=FALSE;
	int w,h;
	GVariant *bytes;
	while(g_variant_iter_next(&iter,"(&s&s&s&sbii@ay)",&id,&title,&icon,&level,&menu_only,&w,&h,&bytes)){
		g_autoptr(GVariant) pixels=bytes;
		menu_still_present|=g_strcmp0(id,menu_item)==0;
		GtkWidget *image=item_icon(icon,w,h,pixels,18);
		gtk_box_append(GTK_BOX(item_rows),home_item(id,title,image,g_str_equal(level,"NeedsAttention"),menu_only));
	}
	if(menu_item && !menu_still_present){clear_menu();focus_first();}
	else if(last_focus && !menu_item)restore_row(last_focus,context);
	position();
}

// Report the processes of items in NeedsAttention; the Go side maps them to
// Nodes with the Node Volume ownership rule.
static void publish_attention(void) {
	g_autoptr(GArray) pids=g_array_new(FALSE,FALSE,sizeof(int));
	gsize count=entries?g_variant_n_children(entries):0;
	for(gsize i=0;i<count;i++) {
		g_autoptr(GVariant) row=g_variant_get_child_value(entries,i);
		const char *id,*level;
		g_variant_get_child(row,0,"&s",&id);
		g_variant_get_child(row,3,"&s",&level);
		int pid=GPOINTER_TO_INT(g_hash_table_lookup(item_pids,id));
		if(pid>1 && g_str_equal(level,"NeedsAttention"))g_array_append_val(pids,pid);
	}
	panelTrayAttention((int *)pids->data,(int)pids->len);
}

static void fetch_pids(void);
static void got_pids(GObject *b,GAsyncResult *result,gpointer data) {
	(void)data;
	g_autoptr(GVariant) reply=g_dbus_connection_call_finish(G_DBUS_CONNECTION(b),result,NULL);
	pids_fetching=FALSE;
	if(!bus || G_DBUS_CONNECTION(b)!=bus)return;
	g_hash_table_remove_all(item_pids);
	gsize count=entries?g_variant_n_children(entries):0;
	for(gsize i=0;i<count;i++) {
		g_autoptr(GVariant) row=g_variant_get_child_value(entries,i);
		char *id;
		g_variant_get_child(row,0,"s",&id);
		g_hash_table_insert(item_pids,id,GINT_TO_POINTER(0));
	}
	if(reply) {
		g_autoptr(GVariant) list=g_variant_get_child_value(reply,0);
		GVariantIter iter;
		const char *id;guint32 pid;
		g_variant_iter_init(&iter,list);
		while(g_variant_iter_next(&iter,"(&su)",&id,&pid))
			if(pid<=G_MAXINT && g_hash_table_contains(item_pids,id))
				g_hash_table_insert(item_pids,g_strdup(id),GINT_TO_POINTER((int)pid));
	}
	publish_attention();
	if(pids_again){pids_again=FALSE;fetch_pids();}
}
static void fetch_pids(void) {
	if(!bus)return;
	if(pids_fetching){pids_again=TRUE;return;}
	pids_fetching=TRUE;
	request("GetItemProcesses",NULL,G_VARIANT_TYPE("(a(su))"),got_pids,NULL);
}
static void track_attention(void) {
	gsize count=entries?g_variant_n_children(entries):0;
	for(gsize i=0;i<count;i++) {
		g_autoptr(GVariant) row=g_variant_get_child_value(entries,i);
		const char *id;
		g_variant_get_child(row,0,"&s",&id);
		if(!g_hash_table_contains(item_pids,id)){fetch_pids();break;}
	}
	publish_attention();
}

static void refresh(void);
static void apply_items(GVariant *next) {
	if(entries && next && g_variant_equal(entries,next))return;
	g_autoptr(GVariant) previous=g_steal_pointer(&entries);
	entries=next?g_variant_ref(next):NULL;
	if(!entries)g_hash_table_remove_all(item_pids);
	track_attention();
	render_strip(previous);
	if(!system_tray_has_items() && system_tray_close())return;
	render();updated();
}
static void got_items(GObject *b,GAsyncResult *result,gpointer data) {
	(void)data;
	g_autoptr(GVariant) reply=g_dbus_connection_call_finish(G_DBUS_CONNECTION(b),result,NULL);
	fetching=FALSE;
	if(!bus || G_DBUS_CONNECTION(b)!=bus)return;
	g_autoptr(GVariant) next=reply?g_variant_get_child_value(reply,0):NULL;
	apply_items(next);
	if(fetch_again){fetch_again=FALSE;refresh();}
}
static void refresh(void) {
	if(!bus)return;
	if(fetching){fetch_again=TRUE;return;}
	fetching=TRUE;
	request("GetItems",NULL,G_VARIANT_TYPE("(a(ssssbiiay))"),got_items,NULL);
}
static void signal_changed(GDBusConnection *b,const char *sender,const char *path,const char *iface,
	const char *name,GVariant *value,gpointer data) {
	(void)b;(void)sender;(void)path;(void)iface;(void)data;
	if(g_str_equal(name,"Changed"))refresh();
	else if(menu_item && g_str_equal(name,"MenuChanged")){
		const char *id;
		g_variant_get(value,"(&s)",&id);
		if(g_str_equal(id,menu_item) && !choose_pending && !open_pending) {
			GtkRoot *root=gtk_widget_get_root(pane);
			GtkWidget *focused=root?gtk_root_get_focus(root):NULL;
			struct menu_button *button=focused?g_object_get_data(G_OBJECT(focused),"menu-action"):NULL;
			menu_fetch(FALSE,button?button->id:focused==back?-2:-1);
		}
	}
}
static void service_visible(GDBusConnection *b,const char *name,const char *owner,gpointer data) {
	(void)b;(void)name;(void)owner;(void)data;refresh();
}
static void service_gone(GDBusConnection *b,const char *name,gpointer data) {
	(void)b;(void)name;(void)data;apply_items(NULL);
}

static GtkWidget *scroll(GtkWidget *child) {
	GtkWidget *s=gtk_scrolled_window_new();
	gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(s),GTK_POLICY_NEVER,GTK_POLICY_AUTOMATIC);
	gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(s),TRUE);
	gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(s),child);
	return s;
}

static void strip_unmapped(GtkWidget *w,gpointer unused) {
	(void)w;(void)unused;
	if(open_pending){++action_serial;open_pending=FALSE;}
	if(attention_tick)gtk_widget_remove_tick_callback(map_strip,attention_tick);
	attention_tick=0;
	attention_start=0;
}

static void strip_state(GtkWidget *w,GtkStateFlags previous,gpointer unused) {
	(void)unused;
	if(!(previous&GTK_STATE_FLAG_INSENSITIVE) && !gtk_widget_is_sensitive(w) && open_pending) {
		++action_serial;
		open_pending=FALSE;
	}
}

static void init_map_button(GtkOverlay *root) {
	map_strip=gtk_overlay_new();
	gtk_widget_set_halign(map_strip,GTK_ALIGN_START);
	gtk_widget_set_valign(map_strip,GTK_ALIGN_START);
	gtk_widget_set_direction(map_strip,GTK_TEXT_DIR_LTR);
	g_signal_connect(map_strip,"unmap",G_CALLBACK(strip_unmapped),NULL);
	g_signal_connect(map_strip,"state-flags-changed",G_CALLBACK(strip_state),NULL);
	map_ink=gtk_drawing_area_new();
	gtk_widget_set_can_target(map_ink,FALSE);
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(map_ink),draw_strip,NULL,NULL);
	gtk_overlay_set_child(GTK_OVERLAY(map_strip),map_ink);

	map_button=gtk_button_new();
	gtk_widget_add_css_class(map_button,"system-tray-action");
	gtk_widget_add_css_class(map_button,"system-tray-overflow");
	gtk_widget_set_focus_on_click(map_button,FALSE);
	gtk_accessible_update_property(GTK_ACCESSIBLE(map_button),GTK_ACCESSIBLE_PROPERTY_LABEL,"All system tray applications",-1);
	gtk_accessible_update_state(GTK_ACCESSIBLE(map_button),GTK_ACCESSIBLE_STATE_EXPANDED,FALSE,-1);
	GtkWidget *overflow=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,4);
	gtk_widget_set_halign(overflow,GTK_ALIGN_CENTER);
	map_count=gtk_label_new("");
	gtk_widget_set_visible(map_count,FALSE);
	gtk_box_append(GTK_BOX(overflow),map_count);
	map_chevron=gtk_drawing_area_new();
	gtk_widget_set_size_request(map_chevron,10,8);
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(map_chevron),draw_chevron,NULL,NULL);
	gtk_box_append(GTK_BOX(overflow),map_chevron);
	gtk_button_set_child(GTK_BUTTON(map_button),overflow);

	map_body=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,0);
	map_icons=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,0);
	gtk_box_set_homogeneous(GTK_BOX(map_icons),TRUE);
	gtk_widget_set_hexpand(map_icons,TRUE);
	gtk_widget_set_margin_top(map_body,2);
	gtk_widget_set_margin_bottom(map_body,2);
	gtk_box_append(GTK_BOX(map_body),map_icons);
	gtk_box_append(GTK_BOX(map_body),map_button);
	gtk_overlay_add_overlay(GTK_OVERLAY(map_strip),map_body);
	gtk_overlay_add_overlay(root,map_strip);
	gtk_widget_set_visible(map_strip,FALSE);
}

static gboolean tray_arrows(GtkEventControllerKey *keys,guint key,guint code,GdkModifierType mods,gpointer unused) {
	(void)keys;(void)code;(void)mods;(void)unused;
	if(key!=GDK_KEY_Up && key!=GDK_KEY_Down)return FALSE;
	GtkRoot *root=gtk_widget_get_root(pane);
	if(!root)return FALSE;
	GtkWidget *focus=gtk_root_get_focus(root);
	GtkWidget *list=menu_item?menu_rows:item_rows;
	gboolean down=key==GDK_KEY_Down;
	GtkWidget *current=focus;
	while(current && gtk_widget_get_parent(current)!=list)
		current=gtk_widget_get_parent(current);
	GtkWidget *first=NULL,*last=NULL,*next=NULL;
	gboolean passed=FALSE;
	for(GtkWidget *w=gtk_widget_get_first_child(list);w;w=gtk_widget_get_next_sibling(w)) {
		GtkWidget *button=menu_item?w:row_button(w,FALSE);
		if(!GTK_IS_BUTTON(button) || !gtk_widget_is_sensitive(button))continue;
		if(!first)first=button;
		if(w==current) {
			passed=TRUE;
			if(!down)next=last;
		} else if(down && passed && !next)next=button;
		last=button;
	}
	if(!next)next=down?first:last;
	if(next)gtk_widget_grab_focus(next);
	return TRUE;
}

void system_tray_init(GtkOverlay *root,void (*fn)(void),gboolean (*open)(void)) {
	updated=fn;
	open_panel=open;
	pages=g_array_new(FALSE,FALSE,sizeof(struct menu_page));
	g_array_set_clear_func(pages,page_clear);
	item_pids=g_hash_table_new_full(g_str_hash,g_str_equal,g_free,NULL);
	init_map_button(root);
	pane=gtk_overlay_new();
	gtk_widget_add_css_class(pane,"system-tray-pane");
	gtk_widget_set_halign(pane,GTK_ALIGN_START);
	gtk_widget_set_valign(pane,GTK_ALIGN_END);
	GtkWidget *surface=gtk_drawing_area_new();
	gtk_widget_set_can_target(surface,FALSE);
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(surface),draw_panel,NULL,NULL);
	gtk_overlay_set_child(GTK_OVERLAY(pane),surface);
	GtkWidget *body=gtk_box_new(GTK_ORIENTATION_VERTICAL,4);
	gtk_widget_set_margin_start(body,11);gtk_widget_set_margin_end(body,11);
	gtk_widget_set_margin_top(body,8);gtk_widget_set_margin_bottom(body,10);
	gtk_overlay_add_overlay(GTK_OVERLAY(pane),body);
	gtk_overlay_set_measure_overlay(GTK_OVERLAY(pane),body,TRUE);
	GtkWidget *header=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,6);
	gtk_widget_add_css_class(header,"system-tray-header");
	back=gtk_button_new_from_icon_name("go-previous-symbolic");
	gtk_widget_add_css_class(back,"system-tray-action");
	gtk_widget_add_css_class(back,"system-tray-back");
	gtk_accessible_update_property(GTK_ACCESSIBLE(back),GTK_ACCESSIBLE_PROPERTY_LABEL,"Back",-1);
	g_signal_connect(back,"clicked",G_CALLBACK(menu_back),NULL);
	gtk_widget_set_visible(back,FALSE);
	gtk_box_append(GTK_BOX(header),back);
	heading=gtk_label_new("System Tray");
	gtk_widget_add_css_class(heading,"system-tray-title");
	gtk_widget_add_css_class(heading,"shell-system-title");
	gtk_label_set_xalign(GTK_LABEL(heading),0);
	gtk_label_set_ellipsize(GTK_LABEL(heading),PANGO_ELLIPSIZE_END);
	gtk_widget_set_hexpand(heading,TRUE);
	gtk_box_append(GTK_BOX(header),heading);
	gtk_box_append(GTK_BOX(body),header);
	item_rows=gtk_box_new(GTK_ORIENTATION_VERTICAL,0);
	icons=scroll(item_rows);
	gtk_box_append(GTK_BOX(body),icons);
	menu_rows=gtk_box_new(GTK_ORIENTATION_VERTICAL,0);
	gtk_widget_add_css_class(menu_rows,"system-tray-menu");
	menu_scroll=scroll(menu_rows);
	gtk_box_append(GTK_BOX(body),menu_scroll);
	gtk_widget_set_visible(menu_scroll,FALSE);
	status=gtk_label_new("");
	gtk_label_set_wrap(GTK_LABEL(status),TRUE);
	gtk_widget_add_css_class(status,"system-tray-status");
	gtk_box_append(GTK_BOX(body),status);
	gtk_widget_set_visible(status,FALSE);
	GtkEventController *keys=gtk_event_controller_key_new();
	g_signal_connect(keys,"key-pressed",G_CALLBACK(tray_arrows),NULL);
	gtk_widget_add_controller(pane,keys);
	gtk_accessible_update_property(GTK_ACCESSIBLE(pane),GTK_ACCESSIBLE_PROPERTY_LABEL,"System Tray",-1);
	gtk_widget_set_visible(pane,FALSE);
	gtk_overlay_add_overlay(root,pane);
}

void system_tray_connect(const char *address) {
	bus=g_dbus_connection_new_for_address_sync(address,G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT|
		G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION,NULL,NULL,NULL);
	if(!bus)return;
	g_dbus_connection_set_exit_on_close(bus,FALSE);
	calls=g_cancellable_new();
	changes=g_dbus_connection_signal_subscribe(bus,DESK,DESK,NULL,PATH,NULL,G_DBUS_SIGNAL_FLAGS_NONE,signal_changed,NULL,NULL);
	service_watch=g_bus_watch_name_on_connection(bus,DESK,G_BUS_NAME_WATCHER_FLAGS_NONE,service_visible,service_gone,NULL,NULL);
}
void system_tray_disconnect(void) {
	if(!bus)return;
	g_bus_unwatch_name(service_watch);
	g_dbus_connection_signal_unsubscribe(bus,changes);
	g_cancellable_cancel(calls);
	g_clear_object(&calls);
	g_clear_object(&bus);
}
