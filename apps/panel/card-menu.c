//go:build linux && cgo && panel

#include "card-menu.h"
#include "analog-glass.h"
#include "map-pointer.h"
#include "shell-type.h"

extern void panelCardMoveRows(uint64_t);
extern void panelMoveWindow(char *,uint64_t);

enum { MENU_WIDTH=188, ROW_HEIGHT=28, OUTPUT_GAP=12 };
enum row_action { ROW_MOVE, ROW_PIN, ROW_CLOSE, ROW_DESTINATION, ROW_BACK };
struct row {
	GtkWidget *button,*item;
	enum row_action action;
	char *node;
	gboolean enabled;
};

static GtkWidget *pane,*rows_box;
static GPtrArray *rows;
static void (*closed)(void);
static uint64_t target;
static gboolean target_pinned;
static int selected=-1,anchor_x;

static void free_row(gpointer data) {
	struct row *r=data;
	g_free(r->node);
	g_free(r);
}

GtkWidget *card_menu_widget(void) {return pane;}
gboolean card_menu_visible(void) {return pane && gtk_widget_get_visible(pane);}
uint64_t card_menu_target(void) {return card_menu_visible()?target:0;}

static void clear_rows(void) {
	GtkWidget *child;
	while((child=gtk_widget_get_first_child(rows_box))) gtk_box_remove(GTK_BOX(rows_box),child);
	g_ptr_array_set_size(rows,0);
	selected=-1;
}

static void select_row(int index,gboolean focus) {
	if(index<0 || index>=(int)rows->len) return;
	selected=index;
	for(guint i=0;i<rows->len;i++) {
		struct row *r=g_ptr_array_index(rows,i);
		analog_item_select(r->item,(int)i==index);
		gtk_accessible_update_state(GTK_ACCESSIBLE(r->button),GTK_ACCESSIBLE_STATE_SELECTED,(int)i==index,-1);
	}
	if(focus) gtk_widget_grab_focus(((struct row *)g_ptr_array_index(rows,index))->button);
}

static void row_focused(GtkEventControllerFocus *focus,gpointer data) {
	(void)focus;
	int index=GPOINTER_TO_INT(data);
	if(index!=selected) select_row(index,FALSE);
}

static void run_row(int index);
static void row_clicked(GtkButton *button,gpointer data) {
	(void)button;
	run_row(GPOINTER_TO_INT(data));
}

static void add_row(const char *label,const char *status,enum row_action action,const char *node,gboolean enabled) {
	int index=(int)rows->len;
	GtkWidget *button=g_object_new(GTK_TYPE_BUTTON,"accessible-role",GTK_ACCESSIBLE_ROLE_MENU_ITEM,NULL);
	gtk_widget_add_css_class(button,"card-menu-row");
	if(action==ROW_CLOSE) gtk_widget_add_css_class(button,"card-menu-close");
	gtk_widget_set_size_request(button,-1,ROW_HEIGHT);
	gtk_widget_set_sensitive(button,enabled);
	GtkWidget *line=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8);
	gtk_widget_add_css_class(line,"card-menu-line");
	gtk_widget_set_can_target(line,FALSE);
	GtkWidget *name=gtk_label_new(label);
	gtk_label_set_single_line_mode(GTK_LABEL(name),TRUE);
	gtk_label_set_ellipsize(GTK_LABEL(name),PANGO_ELLIPSIZE_END);
	gtk_label_set_xalign(GTK_LABEL(name),0);
	gtk_widget_set_hexpand(name,TRUE);
	gtk_box_append(GTK_BOX(line),name);
	if(status && *status) {
		GtkWidget *detail=gtk_label_new(status);
		gtk_widget_add_css_class(detail,"card-menu-status");
		gtk_label_set_single_line_mode(GTK_LABEL(detail),TRUE);
		gtk_box_append(GTK_BOX(line),detail);
	}
	GtkWidget *item=analog_item_new(line);
	gtk_button_set_child(GTK_BUTTON(button),item);
	g_autofree char *accessible=status && *status?g_strdup_printf("%s, %s",label,status):g_strdup(label);
	gtk_accessible_update_property(GTK_ACCESSIBLE(button),GTK_ACCESSIBLE_PROPERTY_LABEL,accessible,-1);
	g_signal_connect(button,"clicked",G_CALLBACK(row_clicked),GINT_TO_POINTER(index));
	GtkEventController *focus=gtk_event_controller_focus_new();
	g_signal_connect(focus,"enter",G_CALLBACK(row_focused),GINT_TO_POINTER(index));
	gtk_widget_add_controller(button,focus);
	gtk_box_append(GTK_BOX(rows_box),button);
	struct row *r=g_new0(struct row,1);
	*r=(struct row){button,item,action,g_strdup(node),enabled};
	g_ptr_array_add(rows,r);
}

void card_menu_add_destination(const char *node,const char *label,const char *status,int enabled) {
	if(rows && card_menu_visible()) add_row(label,status,ROW_DESTINATION,node,enabled!=0);
}

static void select_first(void) {
	for(guint i=0;i<rows->len;i++)
		if(((struct row *)g_ptr_array_index(rows,i))->enabled) {select_row((int)i,TRUE);return;}
}

static void build_main(void) {
	clear_rows();
	add_row("Move to Node…",NULL,ROW_MOVE,NULL,TRUE);
	add_row(target_pinned?"Unpin":"Pin as comms",NULL,ROW_PIN,NULL,TRUE);
	add_row("Close",NULL,ROW_CLOSE,NULL,TRUE);
	select_first();
}

// Destinations come from the same list as the tractor beam.
static void build_move(void) {
	clear_rows();
	panelCardMoveRows(target);
	add_row("‹ Back",NULL,ROW_BACK,NULL,TRUE);
	select_first();
}

static void run_row(int index) {
	if(!card_menu_visible() || index<0 || index>=(int)rows->len) return;
	struct row *r=g_ptr_array_index(rows,index);
	if(!r->enabled) return;
	uint64_t id=target;
	switch(r->action) {
	case ROW_MOVE: build_move(); return;
	case ROW_BACK: build_main(); return;
	case ROW_PIN: {
		gboolean pin=!target_pinned;
		card_menu_close();
		map_pointer_set_window_pin(id,pin);
		return;
	}
	case ROW_CLOSE:
		card_menu_close();
		map_pointer_close_node_window(id);
		return;
	case ROW_DESTINATION: {
		g_autofree char *node=g_strdup(r->node?r->node:"");
		card_menu_close();
		panelMoveWindow(node,id);
		return;
	}
	}
}

// W or A moves up, S or D moves down; neither wraps or lands on a row
// that cannot be chosen.
static void step(int delta) {
	for(int i=selected+delta;i>=0 && i<(int)rows->len;i+=delta)
		if(((struct row *)g_ptr_array_index(rows,i))->enabled) {select_row(i,TRUE);return;}
}

gboolean card_menu_key(guint key,GdkModifierType mods) {
	if(!card_menu_visible()) return FALSE;
	if(mods&(GDK_CONTROL_MASK|GDK_ALT_MASK|GDK_SUPER_MASK|GDK_META_MASK|GDK_HYPER_MASK)) return TRUE;
	switch(gdk_keyval_to_lower(key)) {
	case GDK_KEY_w: case GDK_KEY_a: step(-1); return TRUE;
	case GDK_KEY_s: case GDK_KEY_d: step(1); return TRUE;
	case GDK_KEY_Return: case GDK_KEY_KP_Enter: run_row(selected); return TRUE;
	case GDK_KEY_Escape: card_menu_close(); return TRUE;
	default: return TRUE;
	}
}

static void draw_keys(GtkDrawingArea *area,cairo_t *cr,int w,int h,gpointer data) {
	(void)area;(void)w;(void)h;(void)data;
	const char *keys[]={"W","S","Enter","Esc"};
	const int widths[]={20,20,40,32};
	int x=1;
	for(size_t i=0;i<G_N_ELEMENTS(keys);i++) {
		int r=x+widths[i];
		cairo_move_to(cr,x+3,1);cairo_line_to(cr,r-3,1);
		cairo_line_to(cr,r,4);cairo_line_to(cr,r,14);
		cairo_line_to(cr,r-3,17);cairo_line_to(cr,x+3,17);
		cairo_line_to(cr,x,14);cairo_line_to(cr,x,4);
		cairo_close_path(cr);
		cairo_set_source_rgba(cr,.05,.105,.145,.95);cairo_fill_preserve(cr);
		cairo_set_source_rgb(cr,.34,.48,.56);cairo_set_line_width(cr,1);cairo_stroke(cr);
		PangoLayout *l=pango_cairo_create_layout(cr);
		PangoFontDescription *font=shell_font_description(NULL,9,PANGO_WEIGHT_MEDIUM);
		pango_layout_set_font_description(l,font);pango_font_description_free(font);
		pango_layout_set_text(l,keys[i],-1);
		int tw,th;pango_layout_get_pixel_size(l,&tw,&th);
		cairo_set_source_rgb(cr,.67,.81,.86);
		cairo_move_to(cr,x+(widths[i]-tw)*.5,1+(16-th)*.5);
		pango_cairo_show_layout(cr,l);g_object_unref(l);
		x=r+5;
	}
}

void card_menu_layout(int output_width,int bottom) {
	if(!pane) return;
	int left=anchor_x-MENU_WIDTH/2;
	left=MIN(left,output_width-OUTPUT_GAP-MENU_WIDTH);
	left=MAX(left,OUTPUT_GAP);
	gtk_widget_set_margin_start(pane,left);
	gtk_widget_set_margin_bottom(pane,bottom);
}

gboolean card_menu_open(uint64_t id,int x,int y,int w,int h,gboolean pinned,
		const char *title,const char *app_id,int output_width,int bottom) {
	(void)y;(void)h;
	if(!pane || !id) return FALSE;
	target=id;
	target_pinned=pinned;
	anchor_x=w>0?x+w/2:output_width/2;
	g_autofree char *valid_title=g_utf8_make_valid(title?title:"",-1);
	g_autofree char *valid_app=g_utf8_make_valid(app_id?app_id:"",-1);
	const char *name=*valid_title?valid_title:*valid_app?valid_app:"Untitled window";
	g_autofree char *label=g_strdup_printf("Window actions: %s",name);
	gtk_accessible_update_property(GTK_ACCESSIBLE(rows_box),GTK_ACCESSIBLE_PROPERTY_LABEL,label,-1);
	card_menu_layout(output_width,bottom);
	gtk_widget_set_visible(pane,TRUE);
	build_main();
	return TRUE;
}

gboolean card_menu_close(void) {
	if(!card_menu_visible()) return FALSE;
	gtk_widget_set_visible(pane,FALSE);
	clear_rows();
	target=0;
	map_pointer_card_menu(0);
	if(closed) closed();
	return TRUE;
}

void card_menu_init(GtkOverlay *root,void (*on_closed)(void)) {
	closed=on_closed;
	rows=g_ptr_array_new_with_free_func(free_row);
	pane=gtk_overlay_new();
	gtk_widget_set_halign(pane,GTK_ALIGN_START);
	gtk_widget_set_valign(pane,GTK_ALIGN_END);
	gtk_widget_set_size_request(pane,MENU_WIDTH,-1);
	gtk_overlay_set_child(GTK_OVERLAY(pane),analog_glass_new());
	GtkCssProvider *skin=gtk_css_provider_new();
	gtk_css_provider_load_from_string(skin,
		".card-menu-row, .card-menu-row:hover, .card-menu-row:active, .card-menu-row:focus,"
		" .card-menu-row:focus-visible, .card-menu-row:disabled { background: transparent; border: 0;"
		" box-shadow: none; outline: none; padding: 0; margin: 0; min-height: 0; transform: none; transition: none; }"
		".card-menu-line { padding: 0 10px; }"
		".card-menu-row label { color: #dae8ef; font-size: 12px; font-weight: 600; }"
		".card-menu-row.card-menu-close label { color: #f0c78f; }"
		".card-menu-row label.card-menu-status { color: #8fb0bf; font-size: 11px; font-weight: 500; }"
		".card-menu-row:disabled label { color: #6f8a96; }");
	gtk_style_context_add_provider_for_display(gtk_widget_get_display(pane),GTK_STYLE_PROVIDER(skin),
		GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
	g_object_unref(skin);
	GtkWidget *body=gtk_box_new(GTK_ORIENTATION_VERTICAL,6);
	gtk_widget_set_margin_start(body,6);gtk_widget_set_margin_end(body,6);
	gtk_widget_set_margin_top(body,8);gtk_widget_set_margin_bottom(body,8);
	rows_box=g_object_new(GTK_TYPE_BOX,"orientation",GTK_ORIENTATION_VERTICAL,"spacing",2,
		"accessible-role",GTK_ACCESSIBLE_ROLE_MENU,NULL);
	gtk_box_append(GTK_BOX(body),rows_box);
	GtkWidget *keys=gtk_drawing_area_new();
	gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(keys),18);
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(keys),draw_keys,NULL,NULL);
	gtk_widget_set_margin_start(keys,6);
	gtk_widget_set_can_target(keys,FALSE);
	gtk_accessible_update_property(GTK_ACCESSIBLE(keys),GTK_ACCESSIBLE_PROPERTY_LABEL,
		"W and S choose, Enter runs, Escape closes",-1);
	gtk_box_append(GTK_BOX(body),keys);
	gtk_overlay_add_overlay(GTK_OVERLAY(pane),body);
	gtk_overlay_set_measure_overlay(GTK_OVERLAY(pane),body,TRUE);
	gtk_widget_set_visible(pane,FALSE);
	gtk_overlay_add_overlay(root,pane);
}
