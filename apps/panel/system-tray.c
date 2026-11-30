//go:build linux && cgo && panel

#include "system-tray.h"
#include "analog-button.h"
#include "analog-glass.h"
#include <string.h>

#define DESK "org.mothership.SystemTray1"
#define PATH "/org/mothership/SystemTray"
#define CALL_TIMEOUT 1900

static GtkWidget *pane,*icons,*item_rows,*menu_scroll,*menu_rows,*status;
static GtkWidget *map_button,*map_ink,*map_icons;
static GDBusConnection *bus;
static GCancellable *calls;
static GVariant *entries;
static void (*updated)(void);
static char *menu_item;
static gboolean fetching,fetch_again,choose_pending;
static guint service_watch,changes;
static int menu_parent,viewport_height;
static struct map_frame_box map_box,map_frame;
static enum map_tray_corner map_corner=MAP_TRAY_HIDDEN;
static gboolean map_motion;
static gint64 attention_start;
static guint attention_tick;
static guint action_serial;
static GArray *parents;
// Item ID to registering process (0 when desktopd could not tell). An ID
// never changes process, so only unseen IDs are asked for again.
static GHashTable *item_pids;
static gboolean pids_fetching,pids_again;

extern void panelTrayAttention(int *pids,int count);

static void render(void);
static void focus_first(void);
static void menu_fetch(gboolean prepare);

GtkWidget *system_tray_map_button(void) {return map_button;}

static void clear_box(GtkWidget *box) {
	GtkWidget *child;
	while((child=gtk_widget_get_first_child(box)))gtk_box_remove(GTK_BOX(box),child);
}

static void clear_menu(void) {
	++action_serial;
	choose_pending=FALSE;
	g_clear_pointer(&menu_item,g_free);
	g_array_set_size(parents,0);
	menu_parent=0;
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
	if(!pane || !gtk_widget_get_visible(pane))return FALSE;
	clear_menu();
	gtk_accessible_update_state(GTK_ACCESSIBLE(map_button),GTK_ACCESSIBLE_STATE_EXPANDED,FALSE,-1);
	gtk_widget_set_visible(pane,FALSE);
	gtk_widget_remove_css_class(pane,"system-tray-enter-down");
	gtk_widget_remove_css_class(pane,"system-tray-enter-up");
	gtk_widget_queue_draw(map_ink);
	updated();
	return TRUE;
}

gboolean system_tray_open(void) {
	if(!system_tray_has_items() || !gtk_widget_get_mapped(map_button) ||
			!gtk_widget_is_sensitive(map_button) || gtk_widget_get_visible(pane))return FALSE;
	gtk_accessible_update_state(GTK_ACCESSIBLE(map_button),GTK_ACCESSIBLE_STATE_EXPANDED,TRUE,-1);
	clear_menu();
	if(map_motion)
		gtk_widget_add_css_class(pane,map_tray_bottom(map_corner)?"system-tray-enter-up":"system-tray-enter-down");
	gtk_widget_set_visible(pane,TRUE);
	render();
	focus_first();
	gtk_widget_queue_draw(map_ink);
	updated();
	return TRUE;
}

static void position(void) {
	int preferred=menu_item?260:244;
	int width=MIN(preferred,MAX(64,(int)map_frame.width-24));
	int room=(int)map_frame.height-MAP_TRAY_DEPTH-55;
	int height=MAX(45,MIN(menu_item?290:222,room));
	gboolean below=!map_tray_bottom(map_corner);
	gtk_widget_set_size_request(pane,width,-1);
	gtk_scrolled_window_set_max_content_height(GTK_SCROLLED_WINDOW(icons),height);
	gtk_scrolled_window_set_max_content_height(GTK_SCROLLED_WINDOW(menu_scroll),height);
	gtk_widget_set_valign(pane,below?GTK_ALIGN_START:GTK_ALIGN_END);
	gtk_widget_set_margin_start(pane,(int)(map_tray_left(map_corner)?map_box.x:map_box.x+map_box.width-width));
	gtk_widget_set_margin_top(pane,below?(int)map_box.y+MAP_TRAY_HEIGHT+14:0);
	gtk_widget_set_margin_bottom(pane,below?0:viewport_height-(int)map_box.y+14);
}
void system_tray_place(int height,struct map_frame_box frame,
		enum map_tray_corner corner,gboolean motion) {
	viewport_height=height;
	gboolean changed=map_corner!=corner;
	map_corner=corner;
	map_frame=frame;
	map_box=map_tray_box(frame,corner);
	map_motion=motion;
	gtk_widget_set_visible(map_button,map_box.width>0);
	if(map_box.width<=0) return;
	gtk_widget_set_margin_start(map_button,(int)map_box.x);
	gtk_widget_set_margin_top(map_button,(int)map_box.y);
	gtk_widget_set_size_request(map_button,(int)map_box.width,MAP_TRAY_HEIGHT);
	gtk_widget_set_margin_start(map_icons,map_tray_left(corner)?29:36);
	gtk_widget_set_margin_end(map_icons,map_tray_left(corner)?36:29);
	if(changed) gtk_widget_queue_draw(map_ink);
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

static void strip_path(cairo_t *cr,int width,int height,double inset) {
	double corner=8-inset*(2-G_SQRT2);
	cairo_move_to(cr,inset*(1+G_SQRT2),inset);
	cairo_line_to(cr,width-inset-corner,inset);
	cairo_line_to(cr,width-inset,inset+corner);
	cairo_line_to(cr,width-inset,height-inset);
	cairo_line_to(cr,height+inset*(G_SQRT2-1),height-inset);
	cairo_close_path(cr);
}

static void draw_strip(GtkDrawingArea *area,cairo_t *cr,int width,int height,gpointer unused) {
	(void)area;(void)unused;
	gboolean left=map_tray_left(map_corner),lower=map_tray_bottom(map_corner);
	gboolean open=gtk_widget_get_visible(pane);
	gboolean focus=gtk_widget_has_visible_focus(map_button);
	GtkStateFlags flags=gtk_widget_get_state_flags(map_button);
	cairo_save(cr);
	if(left) {cairo_translate(cr,width,0);cairo_scale(cr,-1,1);}
	if(lower) {cairo_translate(cr,0,height);cairo_scale(cr,1,-1);}
	strip_path(cr,width,height,0);
	cairo_set_source_rgb(cr,focus?.74:open?.46:.45,focus?.92:open?.74:.61,focus?.98:open?.83:.67);
	cairo_fill(cr);
	strip_path(cr,width,height,1);
	cairo_pattern_t *face=cairo_pattern_create_linear(0,0,0,height);
	cairo_pattern_add_color_stop_rgb(face,0,.13,.22,.27);
	cairo_pattern_add_color_stop_rgb(face,1,.04,.09,.13);
	cairo_set_source(cr,face);
	cairo_fill_preserve(cr);
	cairo_pattern_destroy(face);
	if(flags&(GTK_STATE_FLAG_PRELIGHT|GTK_STATE_FLAG_ACTIVE)) {
		cairo_set_source_rgba(cr,.43,.70,.78,flags&GTK_STATE_FLAG_ACTIVE?.05:.14);
		cairo_fill_preserve(cr);
	}
	if(attention_start) {
		cairo_clip(cr);
		double progress=(gdk_frame_clock_get_frame_time(gtk_widget_get_frame_clock(map_button))-attention_start)/470000.;
		double x=-42+(width+42)*progress;
		cairo_pattern_t *sweep=cairo_pattern_create_linear(x,0,x+42,0);
		cairo_pattern_add_color_stop_rgba(sweep,0,1,.81,.51,0);
		cairo_pattern_add_color_stop_rgba(sweep,1,1,.81,.51,.93*CLAMP((1-progress)*4,0,1));
		cairo_set_source(cr,sweep);
		cairo_rectangle(cr,x,1,42,2);
		cairo_fill(cr);
		cairo_pattern_destroy(sweep);
	} else cairo_new_path(cr);
	cairo_restore(cr);
	double x=left?12:width-12,y=height*.5;
	double sign=lower==open?1:-1;
	cairo_move_to(cr,x-3.5,y-1.75*sign);
	cairo_line_to(cr,x,y+1.75*sign);
	cairo_line_to(cr,x+3.5,y-1.75*sign);
	cairo_set_source_rgb(cr,.65,.85,.90);
	cairo_set_line_width(cr,1);
	cairo_stroke(cr);
}

void system_tray_map_region(cairo_region_t *region,GtkWidget *root) {
	graphene_rect_t bounds;
	if(!map_button || !gtk_widget_get_mapped(map_button) || !gtk_widget_is_sensitive(map_button) ||
			!gtk_widget_compute_bounds(map_button,root,&bounds)) return;
	int width=(int)bounds.size.width,height=(int)bounds.size.height;
	for(int row=0;row<height;row++) {
		int cut=map_tray_bottom(map_corner)?height-row-1:row;
		cairo_rectangle_int_t strip={(int)bounds.origin.x+(map_tray_left(map_corner)?0:cut),
			(int)bounds.origin.y+row,width-cut,1};
		// Trim the small exposed corner as well as the long shoulder.
		int tip=MAX(0,7-cut);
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
	clear_box(map_icons);
	gsize count=entries?g_variant_n_children(entries):0;
	gsize slots[3]={0,1,2},used=0,attention=0;
	gboolean raised=FALSE;
	g_autofree char *attention_title=NULL;
	for(gsize i=0;i<count;i++) {
		g_autoptr(GVariant) row=g_variant_get_child_value(entries,i);
		const char *id,*level;
		g_variant_get_child(row,0,"&s",&id);
		g_variant_get_child(row,3,"&s",&level);
		if(!g_str_equal(level,"NeedsAttention")) continue;
		if(attention++==0) g_variant_get_child(row,1,"s",&attention_title);
		raised|=!item_was_attention(previous,id);
		if(count>3 && used<2) slots[used++]=i;
	}
	for(gsize i=0;count>3 && used<2 && i<count;i++) {
		if(used==0 || slots[0]!=i) slots[used++]=i;
	}
	for(gsize i=0;i<MIN(count,3);i++) {
		GtkWidget *cell=gtk_overlay_new();
		gtk_widget_add_css_class(cell,"map-tray-slot");
		GtkWidget *child;
		if(count>3 && i==2) {
			g_autofree char *overflow=g_strdup_printf("+%zu",count-2);
			child=gtk_label_new(overflow);
		} else {
			g_autoptr(GVariant) row=g_variant_get_child_value(entries,slots[i]);
			const char *icon,*level;
			int w,h;
			g_autoptr(GVariant) pixels=NULL;
			g_variant_get(row,"(&s&s&s&sbii@ay)",NULL,NULL,&icon,&level,NULL,&w,&h,&pixels);
			child=item_icon(icon,w,h,pixels,16);
			if(g_str_equal(level,"NeedsAttention")) {
				gtk_widget_add_css_class(cell,"map-tray-attention");
				GtkWidget *mark=gtk_label_new("!");
				gtk_widget_add_css_class(mark,"map-tray-mark");
				gtk_widget_set_halign(mark,GTK_ALIGN_END);
				gtk_widget_set_valign(mark,GTK_ALIGN_START);
				gtk_overlay_add_overlay(GTK_OVERLAY(cell),mark);
			}
		}
		gtk_widget_set_halign(child,GTK_ALIGN_CENTER);
		gtk_widget_set_valign(child,GTK_ALIGN_CENTER);
		gtk_widget_set_can_target(cell,FALSE);
		gtk_overlay_set_child(GTK_OVERLAY(cell),child);
		gtk_box_append(GTK_BOX(map_icons),cell);
	}
	g_autofree char *description=attention==1?g_strdup_printf("%s needs attention",attention_title):
		attention>1?g_strdup_printf("%zu applications need attention",attention):NULL;
	gtk_accessible_update_property(GTK_ACCESSIBLE(map_button),GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,description,-1);
	if(raised && map_motion && gtk_widget_get_mapped(map_button)) {
		attention_start=0;
		if(!attention_tick) attention_tick=gtk_widget_add_tick_callback(map_button,pulse_strip,NULL,NULL);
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

struct menu_button {int id,kind;};
static void menu_click(GtkButton *button,gpointer data) {
	(void)button;
	struct menu_button *info=data;
	if(!menu_item || !bus || choose_pending)return;
	if(info->kind>0){
		g_array_append_val(parents,menu_parent);
		menu_parent=info->id;
		menu_fetch(TRUE);
	} else if(info->kind<0) {
		if(parents->len){
			menu_parent=g_array_index(parents,int,parents->len-1);
			g_array_set_size(parents,parents->len-1);
			menu_fetch(TRUE);
		} else {
			clear_menu();position();focus_first();updated();
		}
	} else {
		choose_pending=TRUE;
		guint stamp=(guint)(g_get_monotonic_time()/1000);
		request("Choose",g_variant_new("(siu)",menu_item,info->id,stamp),G_VARIANT_TYPE_UNIT,choose_done,GUINT_TO_POINTER(++action_serial));
	}
}

static GtkWidget *menu_button(const char *label,int id,int kind,gboolean enabled) {
	GtkWidget *button=gtk_button_new_with_mnemonic(label);
	gtk_widget_set_halign(gtk_button_get_child(GTK_BUTTON(button)),GTK_ALIGN_START);
	gtk_label_set_ellipsize(GTK_LABEL(gtk_button_get_child(GTK_BUTTON(button))),PANGO_ELLIPSIZE_END);
	analog_button_style(button,7,5);
	gtk_widget_set_sensitive(button,enabled);
	struct menu_button *info=g_new(struct menu_button,1);
	*info=(struct menu_button){id,kind};
	g_object_set_data_full(G_OBJECT(button),"menu-action",info,g_free);
	g_signal_connect(button,"clicked",G_CALLBACK(menu_click),info);
	return button;
}

static void menu_loaded(GObject *b,GAsyncResult *result,gpointer data) {
	guint serial=GPOINTER_TO_UINT(data);
	g_autoptr(GVariant) reply=g_dbus_connection_call_finish(G_DBUS_CONNECTION(b),result,NULL);
	if(serial!=action_serial || !menu_item || !gtk_widget_get_visible(pane))return;
	clear_box(menu_rows);
	gtk_box_append(GTK_BOX(menu_rows),menu_button("‹  Back",0,-1,TRUE));
	gtk_widget_set_visible(status,FALSE);
	if(!reply) {show_error("This app’s menu is unavailable.");updated();return;}
	g_autoptr(GVariant) list=g_variant_get_child_value(reply,0);
	GVariantIter iter;
	int id,state;gboolean enabled,child;
	const char *label,*type;
	g_variant_iter_init(&iter,list);
	int count=0;
	while(g_variant_iter_next(&iter,"(i&sbb&si)",&id,&label,&enabled,&child,&type,&state)){
		if(g_str_equal(type,"separator")){
			gtk_box_append(GTK_BOX(menu_rows),gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
			continue;
		}
		g_autofree char *caption=g_strdup_printf("%s%s%s",
			g_str_equal(type,"checkmark")?(state==1?"✓  ":"□  "):
			g_str_equal(type,"radio")?(state==1?"●  ":"○  "):"",
			*label?label:"Menu item",child?"  ›":"");
		gtk_box_append(GTK_BOX(menu_rows),menu_button(caption,id,child?1:0,enabled));
		count++;
	}
	if(count==0)show_error("No actions from this application.");
	gtk_widget_grab_focus(gtk_widget_get_first_child(menu_rows));
	updated();
}

static void menu_fetch(gboolean prepare) {
	if(!bus || !menu_item)return;
	gtk_widget_set_visible(icons,FALSE);
	gtk_widget_set_visible(menu_scroll,TRUE);
	gtk_widget_set_visible(status,FALSE);
	position();
	request("GetMenu",g_variant_new("(sib)",menu_item,menu_parent,prepare),G_VARIANT_TYPE("(a(isbbsi))"),
		menu_loaded,GUINT_TO_POINTER(++action_serial));
}

struct open_result {char *id;guint serial;};
static void item_opened(GObject *b,GAsyncResult *result,gpointer data) {
	struct open_result *op=data;
	g_autoptr(GVariant) reply=g_dbus_connection_call_finish(G_DBUS_CONNECTION(b),result,NULL);
	if(op->serial==action_serial && gtk_widget_get_visible(pane)){
		gboolean wants_menu=FALSE;
		if(!reply)show_error("The application did not respond.");
		else {
			g_variant_get(reply,"(b)",&wants_menu);
			if(wants_menu){
				menu_item=g_steal_pointer(&op->id);
				menu_fetch(TRUE);
			} else system_tray_close();
		}
	}
	g_free(op->id);g_free(op);
}

static void open_item(GtkWidget *button,gboolean context) {
	const char *id=g_object_get_data(G_OBJECT(button),"tray-id");
	if(!id || !bus)return;
	struct open_result *op=g_new0(struct open_result,1);
	op->id=g_strdup(id);op->serial=++action_serial;
	graphene_rect_t pos=GRAPHENE_RECT_INIT(0,0,0,0);
	GtkRoot *root=gtk_widget_get_root(button);
	gboolean have_pos=root && gtk_widget_compute_bounds(button,GTK_WIDGET(root),&pos);
	int x=have_pos?(int)(pos.origin.x+pos.size.width/2):0;
	int y=have_pos?(int)(pos.origin.y+pos.size.height/2):0;
	request("Open",g_variant_new("(sbii)",id,context,x,y),G_VARIANT_TYPE("(b)"),item_opened,op);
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
	if(first) first=g_object_get_data(G_OBJECT(first),"tray-action");
	if(first)gtk_widget_grab_focus(first);
}

static GtkWidget *home_item(GtkWidget *button,GtkWidget *image,const char *title,
		gboolean attention,gboolean menu_only) {
	GtkWidget *row=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8);
	gtk_widget_add_css_class(row,"map-tray-row");
	if(attention) gtk_widget_add_css_class(row,"map-tray-attention");
	gtk_box_append(GTK_BOX(row),image);
	GtkWidget *copy=gtk_box_new(GTK_ORIENTATION_VERTICAL,1);
	gtk_widget_set_hexpand(copy,TRUE);
	GtkWidget *label=gtk_label_new(title);
	gtk_label_set_xalign(GTK_LABEL(label),0);
	gtk_label_set_ellipsize(GTK_LABEL(label),PANGO_ELLIPSIZE_END);
	gtk_box_append(GTK_BOX(copy),label);
	if(attention) {
		GtkWidget *state=gtk_label_new("Needs attention");
		gtk_widget_add_css_class(state,"map-tray-state");
		gtk_label_set_xalign(GTK_LABEL(state),0);
		gtk_label_set_ellipsize(GTK_LABEL(state),PANGO_ELLIPSIZE_END);
		gtk_box_append(GTK_BOX(copy),state);
	}
	gtk_box_append(GTK_BOX(row),copy);
	gtk_button_set_label(GTK_BUTTON(button),menu_only?"Menu":"Open");
	analog_button_style(button,7,4);
	gtk_box_append(GTK_BOX(row),button);
	g_object_set_data(G_OBJECT(row),"tray-action",button);
	return row;
}

static GtkWidget *item_button(const char *id,const char *title,gboolean attention,gboolean menu_only) {
	GtkWidget *button=gtk_button_new();
	gtk_accessible_update_property(GTK_ACCESSIBLE(button),GTK_ACCESSIBLE_PROPERTY_LABEL,title,
		GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,menu_only?"Opens the application menu":
			attention?"Application needs attention":"Activates the application",-1);
	g_object_set_data_full(G_OBJECT(button),"tray-id",g_strdup(id),g_free);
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

static void render(void) {
	if(!pane || !gtk_widget_get_visible(pane))return;
	GtkWidget *focused=gtk_root_get_focus(gtk_widget_get_root(pane));
	g_autofree char *last_focus=focused?g_strdup(g_object_get_data(G_OBJECT(focused),"tray-id")):NULL;
	GtkWidget *next_focus=NULL;
	clear_box(item_rows);
	if(!entries)return;
	gboolean menu_still_present=FALSE;
	for(int pass=0;pass<2;pass++) {
		GVariantIter iter;
		g_variant_iter_init(&iter,entries);
		const char *id,*title,*icon,*level;
		gboolean menu_only;int w,h;
		GVariant *bytes;
		while(g_variant_iter_next(&iter,"(&s&s&s&sbii@ay)",&id,&title,&icon,&level,&menu_only,&w,&h,&bytes)){
			g_autoptr(GVariant) pixels=bytes;
			gboolean attention=g_str_equal(level,"NeedsAttention");
			if(attention!=(pass==0)) continue;
			menu_still_present|=g_strcmp0(id,menu_item)==0;
			GtkWidget *button=item_button(id,title,attention,menu_only);
			GtkWidget *image=item_icon(icon,w,h,pixels,20);
			gtk_box_append(GTK_BOX(item_rows),home_item(button,image,title,attention,menu_only));
			if(last_focus && g_str_equal(id,last_focus))next_focus=button;
		}
	}
	if(menu_item && !menu_still_present){clear_menu();focus_first();}
	else if(last_focus && !menu_item) {if(next_focus)gtk_widget_grab_focus(next_focus);else focus_first();}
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
		if(g_str_equal(id,menu_item) && !choose_pending)menu_fetch(FALSE);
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

static void map_button_state(GtkWidget *widget,GtkStateFlags previous,gpointer data) {
	(void)widget;(void)previous;(void)data;
	gtk_widget_queue_draw(map_ink);
}

static void init_map_button(GtkOverlay *root) {
	map_button=gtk_button_new();
	gtk_widget_add_css_class(map_button,"map-tray-button");
	gtk_widget_set_halign(map_button,GTK_ALIGN_START);
	gtk_widget_set_valign(map_button,GTK_ALIGN_START);
	gtk_widget_set_focus_on_click(map_button,FALSE);
	gtk_accessible_update_property(GTK_ACCESSIBLE(map_button),GTK_ACCESSIBLE_PROPERTY_LABEL,"System Tray",-1);
	gtk_accessible_update_state(GTK_ACCESSIBLE(map_button),GTK_ACCESSIBLE_STATE_EXPANDED,FALSE,-1);
	GtkWidget *surface=gtk_overlay_new();
	map_ink=gtk_drawing_area_new();
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(map_ink),draw_strip,NULL,NULL);
	gtk_overlay_set_child(GTK_OVERLAY(surface),map_ink);
	map_icons=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,2);
	gtk_box_set_homogeneous(GTK_BOX(map_icons),TRUE);
	gtk_widget_set_margin_top(map_icons,2);
	gtk_widget_set_margin_bottom(map_icons,2);
	gtk_widget_set_can_target(map_icons,FALSE);
	gtk_overlay_add_overlay(GTK_OVERLAY(surface),map_icons);
	gtk_button_set_child(GTK_BUTTON(map_button),surface);
	g_signal_connect(map_button,"state-flags-changed",G_CALLBACK(map_button_state),NULL);
	gtk_overlay_add_overlay(root,map_button);
	gtk_widget_set_visible(map_button,FALSE);
}

void system_tray_init(GtkOverlay *root,void (*fn)(void)) {
	updated=fn;
	parents=g_array_new(FALSE,FALSE,sizeof(int));
	item_pids=g_hash_table_new_full(g_str_hash,g_str_equal,g_free,NULL);
	init_map_button(root);
	pane=gtk_overlay_new();
	gtk_widget_set_halign(pane,GTK_ALIGN_START);
	gtk_widget_set_valign(pane,GTK_ALIGN_END);
	gtk_overlay_set_child(GTK_OVERLAY(pane),analog_glass_new());
	GtkCssProvider *skin=gtk_css_provider_new();
	gtk_css_provider_load_from_string(skin,
		".system-tray-title { color: #d7e9f3; font-size: 14px; }"
		".map-tray-button, .map-tray-button:hover, .map-tray-button:active, .map-tray-button:focus-visible {"
			"background: none; border: 0; border-radius: 0; padding: 0; margin: 0; box-shadow: none; outline: none; min-width: 0; min-height: 0; }"
		".map-tray-slot { background: #09192380; border-right: 1px solid #52778859; color: #b2d4df; }"
		".map-tray-slot.map-tray-attention { box-shadow: inset 0 -1px #e2aa59; }"
		".map-tray-attention { background: #d2994026; color: #ffd28e; }"
		".map-tray-mark { font-size: 10px; font-weight: bold; margin-right: 3px; }"
		".map-tray-row { padding: 3px 4px; min-height: 35px; color: #d7eef5; }"
		".map-tray-row.map-tray-attention { color: #ffd28e; }"
		".map-tray-state { font-size: 11px; color: #ffd28e; }"
		"@keyframes tray-down { from { transform: translateY(-4px); opacity: 0; } to { transform: translateY(0); opacity: 1; } }"
		"@keyframes tray-up { from { transform: translateY(4px); opacity: 0; } to { transform: translateY(0); opacity: 1; } }"
		".system-tray-enter-down { animation: tray-down 160ms ease-out; }"
		".system-tray-enter-up { animation: tray-up 160ms ease-out; }"
		".system-tray-menu separator { background: #355660; border: 0; min-height: 1px; }");
	gtk_style_context_add_provider_for_display(gtk_widget_get_display(pane),GTK_STYLE_PROVIDER(skin),GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
	g_object_unref(skin);
	GtkWidget *body=gtk_box_new(GTK_ORIENTATION_VERTICAL,6);
	gtk_widget_set_margin_start(body,12);gtk_widget_set_margin_end(body,12);
	gtk_widget_set_margin_top(body,10);gtk_widget_set_margin_bottom(body,10);
	gtk_overlay_add_overlay(GTK_OVERLAY(pane),body);
	gtk_overlay_set_measure_overlay(GTK_OVERLAY(pane),body,TRUE);
	GtkWidget *caption=gtk_label_new("SYSTEM TRAY");
	gtk_widget_add_css_class(caption,"system-tray-title");
	gtk_widget_add_css_class(caption,"shell-system-title");
	gtk_widget_set_halign(caption,GTK_ALIGN_START);
	gtk_box_append(GTK_BOX(body),caption);
	GtkWidget *divider=gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
	gtk_widget_add_css_class(divider,"system-tray-divider");
	gtk_box_append(GTK_BOX(body),divider);
	item_rows=gtk_box_new(GTK_ORIENTATION_VERTICAL,5);
	icons=scroll(item_rows);
	gtk_box_append(GTK_BOX(body),icons);
	menu_rows=gtk_box_new(GTK_ORIENTATION_VERTICAL,3);
	gtk_widget_add_css_class(menu_rows,"system-tray-menu");
	menu_scroll=scroll(menu_rows);
	gtk_box_append(GTK_BOX(body),menu_scroll);
	gtk_widget_set_visible(menu_scroll,FALSE);
	status=gtk_label_new("");
	gtk_label_set_wrap(GTK_LABEL(status),TRUE);
	gtk_widget_add_css_class(status,"notification-meta");
	gtk_box_append(GTK_BOX(body),status);
	gtk_widget_set_visible(status,FALSE);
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
