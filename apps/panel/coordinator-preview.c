//go:build linux && cgo && panel

#include "../../internal/shellpaint/paint.h"
#include "coordinator-preview.h"
#include "analog-button.h"
#include "analog-glass.h"
#include "home-panel.h"
#include "map_hud.h"
#include <math.h>

extern void panelCoordinatorOpen(char *);
extern void panelCoordinatorAction(char *, char *);
extern void panelCoordinatorClosed(void);
extern void panelCoordinatorLayoutChanged(void);
extern void panelCoordinatorSettings(char *,char *,char *,char *);

static GtkWidget *slide,*pane,*title_label,*scope_label,*scroll,*body,*actions,*entry;
static GtkWidget *composer,*work_button,*first,*opener,*provider,*provider_options,*provider_settings;
static GtkWidget *delegation,*delegation_body,*detail,*detail_title,*detail_status,*detail_body;
static GtkWidget *current_body;
static GtkWidget *decision_bar,*send_button,*send_label,*completion;
static GtkWidget *completion_button,*completion_label,*completion_list;
static guint completion_selected;
static const struct {
	const char *label,*value;
} completion_policies[]={
	{"Home chooses completion",""},
	{"Review before completion","review"},
	{"Complete automatically","automatic"},
};
static char *prior_focus;
static double prior_scroll;
static gboolean was_at_tail,follow_thread;
static gboolean focus_outside;
static gboolean composing;
static guint scroll_pending;
static char *draft_scope;
static GHashTable *drafts;
static void (*close_pane)(void),(*open_pane)(void),(*region_changed)(void);
static gboolean split_mode;
static gboolean comms_open;
static guint slide_tick;
static double slide_progress,slide_from;
static gint64 slide_started;
static int reserved,detail_left,detail_top,detail_right,detail_bottom,detail_w,detail_h;
static gboolean detail_compact;

typedef struct { GtkWidget parent; } CommsSlide;
typedef struct { GtkWidgetClass parent; } CommsSlideClass;
G_DEFINE_TYPE(CommsSlide,comms_slide,GTK_TYPE_WIDGET)

static void slide_dispose(GObject *object) {
	GtkWidget *child=gtk_widget_get_first_child(GTK_WIDGET(object));
	if(child) gtk_widget_unparent(child);
	G_OBJECT_CLASS(comms_slide_parent_class)->dispose(object);
}

static void slide_measure(GtkWidget *widget,GtkOrientation orientation,int for_size,
		int *minimum,int *natural,int *min_baseline,int *nat_baseline) {
	gtk_widget_measure(gtk_widget_get_first_child(widget),orientation,for_size,minimum,natural,min_baseline,nat_baseline);
}

static void slide_allocate(GtkWidget *widget,int width,int height,int baseline) {
	// Translate the fully allocated pane. A shrinking allocation makes GTK
	// remeasure the form at every intermediate width.
	GskTransform *position=NULL;
	if(slide_progress<1.)
		position=gsk_transform_translate(NULL,&GRAPHENE_POINT_INIT(round(width*(slide_progress-1.)),0));
	gtk_widget_allocate(gtk_widget_get_first_child(widget),width,height,baseline,position);
}

static void slide_snapshot(GtkWidget *widget,GtkSnapshot *snapshot) {
	gtk_widget_snapshot_child(widget,gtk_widget_get_first_child(widget),snapshot);
}

static void comms_slide_class_init(CommsSlideClass *class) {
	G_OBJECT_CLASS(class)->dispose=slide_dispose;
	GtkWidgetClass *widget=GTK_WIDGET_CLASS(class);
	widget->measure=slide_measure;
	widget->size_allocate=slide_allocate;
	widget->snapshot=slide_snapshot;
}

static void comms_slide_init(CommsSlide *self) {
	gtk_widget_set_overflow(GTK_WIDGET(self),GTK_OVERFLOW_HIDDEN);
}

// The machined finish presents Comms as a case: the title on the plate and the
// rest in a display set into it. Layout and behaviour are the shared ones.
static GtkWidget *case_head;
enum { CASE_FLANGE=32, CASE_EDGE=14, CASE_FOOT=16 };
enum { COMMS_SECTION_GAP=8, COMMS_ROW_GAP=4 };

static GtkWidget *make_label(const char *text,const char *style) {
	GtkWidget *label=gtk_label_new(text);
	gtk_label_set_xalign(GTK_LABEL(label),0);
	gtk_label_set_wrap(GTK_LABEL(label),TRUE);
	gtk_label_set_wrap_mode(GTK_LABEL(label),PANGO_WRAP_WORD_CHAR);
	if(style && *style) gtk_widget_add_css_class(label,style);
	return label;
}

static void request(GtkButton *button,gpointer unused) {
	(void)unused;
	const char *action=g_object_get_data(G_OBJECT(button),"coordinator-action");
	const char *value=g_object_get_data(G_OBJECT(button),"coordinator-value");
	panelCoordinatorAction((char *)action,(char *)(value?value:""));
}

static GtkWidget *button_new(const char *text,const char *action,const char *value) {
	GtkWidget *button=gtk_button_new_with_label(text);
	analog_button_style(button,8,4);
	g_object_set_data_full(G_OBJECT(button),"coordinator-action",g_strdup(action),g_free);
	g_object_set_data_full(G_OBJECT(button),"coordinator-value",g_strdup(value),g_free);
	g_autofree char *focus=g_strdup_printf("coordinator-%s-%s",action,value);
	gtk_widget_set_name(button,focus);
	g_signal_connect(button,"clicked",G_CALLBACK(request),NULL);
	return button;
}

static void close_clicked(GtkButton *button,gpointer unused) {
	(void)button;(void)unused;
	close_pane();
}

static void open_clicked(GtkButton *button,gpointer unused) {
	(void)button;(void)unused;
	open_pane();
}

static void enter_objective(GtkEntry *input,gpointer unused) {
	(void)unused;
	panelCoordinatorAction((char *)g_object_get_data(G_OBJECT(entry),"coordinator-mode"),
		(char *)gtk_editable_get_text(GTK_EDITABLE(input)));
}

static void send_clicked(GtkButton *button,gpointer unused) {
	(void)button;(void)unused;
	enter_objective(GTK_ENTRY(entry),NULL);
}
static void preedit_changed(GtkText *text,const char *preedit,gpointer unused) {
	(void)text;(void)unused;
	composing=preedit && *preedit;
}

static void comms_shape(cairo_t *cr,double x,double y,double width,double height,double cut) {
	cairo_move_to(cr,x+cut,y);
	cairo_line_to(cr,x+width,y);
	cairo_line_to(cr,x+width,y+height-cut);
	cairo_line_to(cr,x+width-cut,y+height);
	cairo_line_to(cr,x,y+height);
	cairo_line_to(cr,x,y+cut);
	cairo_close_path(cr);
}

static void draw_comms_surface(GtkDrawingArea *area,cairo_t *cr,int w,int h,gpointer data) {
	(void)area;
	const double cut=GPOINTER_TO_INT(data);
	if(shell.machined && cut==16) {
		// The crown follows the laid-out title row, so the display starts under it.
		double crown=46;
		graphene_rect_t head;
		if(case_head && gtk_widget_compute_bounds(case_head,GTK_WIDGET(area),&head))
			crown=head.origin.y+head.size.height+4;
		if(w<CASE_FLANGE+CASE_EDGE+60 || h<crown+CASE_FOOT+40) return;
		const struct shell_point plate[]={{12,0},{w-22,0},{w,22},{w,h-12},{w-12,h},{12,h},{0,h-12},{0,12}};
		shell_metal(cr,plate,G_N_ELEMENTS(plate),NULL,0,shell.metal,0,0);
		shell_fastener(cr,21,crown*.5,4.6,TRUE);
		// Grip flange: a knurled slot milled beside the display.
		const double slot=MIN(130,(h-crown)*.26);
		struct shell_point grip[8],display[8];
		shell_octagon(grip,10,crown+18,13,slot,4);
		shell_well(cr,grip,8,shell_mix(shell.metal,SHELL_BLACK,.4),TRUE,TRUE);
		cairo_save(cr);
		shell_contour(cr,grip,8,1);
		cairo_clip(cr);
		shell_ink(cr,shell_mix(shell.metal,SHELL_BLACK,.66),1);
		for(int j=0;j*3<slot;j++) for(int i=0;i<4;i++)
			cairo_rectangle(cr,11.5+i*3+(j%2?1.5:0),crown+19.5+j*3,1.4,1.4);
		cairo_fill(cr);
		cairo_restore(cr);
		shell_fastener(cr,16,h-17,3.8,TRUE);
		shell_octagon(display,CASE_FLANGE,crown,w-CASE_FLANGE-CASE_EDGE,h-crown-CASE_FOOT,11);
		shell_well(cr,display,8,shell.glass,FALSE,TRUE);
		return;
	}
	if(MIN(w,h)<2*cut) return;
	cairo_pattern_t *fill=cairo_pattern_create_linear(w*.12,0,w*.85,h);
	shell_stop(fill,0,shell.header,.98);
	shell_stop(fill,.47,shell.glass,.98);
	shell_stop(fill,1,shell.well,.98);
	comms_shape(cr,0,0,w,h,cut);
	cairo_set_source(cr,fill);
	cairo_fill(cr);
	cairo_pattern_destroy(fill);

	cairo_pattern_t *seam=cairo_pattern_create_linear(0,0,w,h);
	shell_stop(seam,0,shell.member_edge,.94);
	shell_stop(seam,.44,shell.header,.86);
	shell_stop(seam,1,shell.edge,.82);
	comms_shape(cr,.5,.5,w-1,h-1,cut-(2-sqrt(2))*.5);
	cairo_set_source(cr,seam);
	cairo_set_line_width(cr,1);
	cairo_stroke(cr);
	cairo_pattern_destroy(seam);
}

static void draw_insignia(GtkDrawingArea *area,cairo_t *cr,int w,int h,gpointer unused) {
	(void)area;(void)unused;
	comms_shape(cr,0,0,w,h,8);
	shell_ink(cr,shell_mix(shell.focus,shell.glass,.45),.23);
	cairo_fill(cr);
	cairo_scale(cr,w/40.,h/40.);
	shell_ink(cr,shell.accent,1);
	cairo_set_line_width(cr,1.45);
	cairo_move_to(cr,7,14);cairo_line_to(cr,7,9);cairo_line_to(cr,12,4);cairo_line_to(cr,20,4);
	cairo_move_to(cr,33,25);cairo_line_to(cr,33,31);cairo_line_to(cr,28,36);cairo_line_to(cr,20,36);
	cairo_move_to(cr,8,27);cairo_line_to(cr,13,27);cairo_line_to(cr,17,15);cairo_line_to(cr,22,24);
	cairo_line_to(cr,26,9);cairo_line_to(cr,29,16);cairo_line_to(cr,33,16);
	cairo_stroke(cr);
}

static GtkWidget *surface_new(int cut) {
	GtkWidget *surface=gtk_drawing_area_new();
	gtk_widget_set_can_target(surface,FALSE);
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(surface),draw_comms_surface,GINT_TO_POINTER(cut),NULL);
	return surface;
}

static GtkWidget *scroll_new(GtkWidget **content,int gap) {
	GtkWidget *container=gtk_scrolled_window_new();
	gtk_widget_add_css_class(container,"notification-log-scroll");
	gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(container),GTK_POLICY_NEVER,GTK_POLICY_AUTOMATIC);
	gtk_widget_set_vexpand(container,TRUE);
	*content=gtk_box_new(GTK_ORIENTATION_VERTICAL,gap);
	gtk_widget_set_margin_end(*content,8);
	gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(container),*content);
	return container;
}

enum { SETTING_MODEL, SETTING_EFFORT, SETTING_MODE, SETTING_SPEED, SETTING_COUNT };

typedef struct {
	char *id,*label,*default_effort;
	char **efforts;
	gboolean is_default;
} CatalogModel;

static GtkWidget *settings_form,*settings_status,*settings_entries[SETTING_COUNT],*settings_choices[2];
static GtkWidget *settings_labels[G_N_ELEMENTS(settings_choices)],*settings_advanced,*settings_advanced_button;
static GPtrArray *settings_values[2],*settings_catalog;
static GtkWidget *settings_list[2],*settings_scroll[2];
static guint settings_selected[2];
static int settings_list_height[2];

static void catalog_model_free(gpointer data) {
	CatalogModel *model=data;
	g_free(model->id);
	g_free(model->label);
	g_free(model->default_effort);
	g_strfreev(model->efforts);
	g_free(model);
}

static const char *settings_value(unsigned i) {
	if(i>=G_N_ELEMENTS(settings_choices)) return gtk_editable_get_text(GTK_EDITABLE(settings_entries[i]));
	GPtrArray *values=settings_values[i];
	guint selected=settings_selected[i];
	if(!values || selected>=values->len) return "";
	const char *choice=g_ptr_array_index(values,selected);
	return choice?choice:gtk_editable_get_text(GTK_EDITABLE(settings_entries[i]));
}

static void append_setting(unsigned i,GPtrArray *values,const char *label,const char *value) {
	GtkWidget *item=gtk_label_new(label);
	gtk_label_set_xalign(GTK_LABEL(item),0);
	gtk_label_set_ellipsize(GTK_LABEL(item),PANGO_ELLIPSIZE_END);
	gtk_label_set_max_width_chars(GTK_LABEL(item),23);
	gtk_list_box_append(GTK_LIST_BOX(settings_list[i]),item);
	g_ptr_array_add(values,g_strdup(value));
}

static void setting_expanded(unsigned i,gboolean shown) {
	if(gtk_widget_get_visible(settings_scroll[i])==shown) return;
	gtk_widget_set_visible(settings_scroll[i],shown);
	gtk_accessible_update_state(GTK_ACCESSIBLE(settings_choices[i]),GTK_ACCESSIBLE_STATE_EXPANDED,shown,-1);
}

static gboolean position_settings_list(GtkOverlay *overlay,GtkWidget *child,GdkRectangle *rect,gpointer unused) {
	(void)unused;
	for(unsigned i=0;i<G_N_ELEMENTS(settings_scroll);i++) {
		if(child!=settings_scroll[i]) continue;
		GtkWidget *surface=GTK_WIDGET(overlay);
		graphene_rect_t anchor;
		if(!gtk_widget_compute_bounds(settings_choices[i],surface,&anchor)) return FALSE;
		int extent=settings_list_height[i];
		int top=(int)anchor.origin.y;
		int below=top+(int)anchor.size.height+2;
		int available=gtk_widget_get_height(surface)-below-8;
		gboolean above=available<extent && top-10>available;
		int height=MAX(1,MIN(extent,above?top-10:available));
		*rect=(GdkRectangle){(int)anchor.origin.x,above?top-height-2:below,(int)anchor.size.width,height};
		return TRUE;
	}
	return FALSE;
}

static void completion_expanded(gboolean shown) {
	if(gtk_widget_get_visible(completion_list)==shown) return;
	gtk_widget_set_visible(completion_list,shown);
	gtk_accessible_update_state(GTK_ACCESSIBLE(completion_button),GTK_ACCESSIBLE_STATE_EXPANDED,shown,-1);
}

gboolean coordinator_preview_close_choice(void) {
	if(completion_list && gtk_widget_get_mapped(completion_list)) {
		completion_expanded(FALSE);
		gtk_widget_grab_focus(completion_button);
		return TRUE;
	}
	for(unsigned i=0;i<G_N_ELEMENTS(settings_scroll);i++) {
		if(settings_scroll[i] && gtk_widget_get_visible(settings_scroll[i]) && gtk_widget_get_visible(settings_form)) {
			setting_expanded(i,FALSE);
			gtk_widget_grab_focus(settings_choices[i]);
			return TRUE;
		}
	}
	return FALSE;
}

static void select_setting(unsigned i,guint choice) {
	settings_selected[i]=choice;
	GtkListBoxRow *row=gtk_list_box_get_row_at_index(GTK_LIST_BOX(settings_list[i]),choice);
	const char *label=gtk_label_get_text(GTK_LABEL(gtk_list_box_row_get_child(row)));
	gtk_label_set_text(GTK_LABEL(settings_labels[i]),label);
	gtk_accessible_update_property(GTK_ACCESSIBLE(settings_choices[i]),GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,label,-1);
	gtk_list_box_select_row(GTK_LIST_BOX(settings_list[i]),row);
	gtk_widget_set_visible(settings_entries[i],choice==settings_values[i]->len-1);
}

static CatalogModel *catalog_model(const char *id) {
	if(!settings_catalog) return NULL;
	for(guint i=0;i<settings_catalog->len;i++) {
		CatalogModel *model=g_ptr_array_index(settings_catalog,i);
		if((!*id && model->is_default) || g_str_equal(model->id,id)) return model;
	}
	return NULL;
}

static void set_setting_choices(unsigned i,const char *value,const char *model_id) {
	GtkWidget *child;
	while((child=gtk_widget_get_first_child(settings_list[i]))) gtk_list_box_remove(GTK_LIST_BOX(settings_list[i]),child);
	GPtrArray *choices=g_ptr_array_new_with_free_func(g_free);
	CatalogModel *effort_model=i==SETTING_EFFORT?catalog_model(model_id):NULL;
	g_autofree char *effort_default=effort_model && *effort_model->default_effort?
		g_strdup_printf("Default (%s)",effort_model->default_effort):NULL;
	append_setting(i,choices,effort_default?effort_default:"Provider default","");
	if(i==SETTING_MODEL && settings_catalog) {
		for(guint j=0;j<settings_catalog->len;j++) {
			CatalogModel *model=g_ptr_array_index(settings_catalog,j);
			if(*model->id && !g_str_equal(model->id,"default"))
				append_setting(i,choices,model->label,model->id);
		}
	}
	if(effort_model) {
		for(char **effort=effort_model->efforts;*effort;effort++)
			append_setting(i,choices,*effort,*effort);
	}
	append_setting(i,choices,"Custom…",NULL);
	guint selected=choices->len-1;
	for(guint j=0;j+1<choices->len;j++) {
		if(g_str_equal(g_ptr_array_index(choices,j),value)) {
			selected=j;
			break;
		}
	}
	g_clear_pointer(&settings_values[i],g_ptr_array_unref);
	settings_values[i]=choices;
	settings_list_height[i]=MIN(choices->len,5)*26+2;
	if(gtk_widget_get_visible(settings_scroll[i])) gtk_widget_queue_allocate(pane);
	gtk_editable_set_text(GTK_EDITABLE(settings_entries[i]),selected==choices->len-1?value:"");
	select_setting(i,selected);
}

static void settings_option_activated(GtkListBox *list,GtkListBoxRow *row,gpointer data) {
	(void)list;
	unsigned i=GPOINTER_TO_UINT(data);
	select_setting(i,gtk_list_box_row_get_index(row));
	setting_expanded(i,FALSE);
	if(i==SETTING_MODEL) set_setting_choices(SETTING_EFFORT,"",settings_value(SETTING_MODEL));
	gtk_widget_grab_focus(gtk_widget_get_visible(settings_entries[i])?settings_entries[i]:settings_choices[i]);
}

static void settings_expand_clicked(GtkButton *button,gpointer data) {
	(void)button;
	unsigned i=GPOINTER_TO_UINT(data);
	gboolean show=!gtk_widget_get_visible(settings_scroll[i]);
	setting_expanded(1-i,FALSE);
	setting_expanded(i,show);
	if(show) {
		GtkListBoxRow *row=gtk_list_box_get_row_at_index(GTK_LIST_BOX(settings_list[i]),settings_selected[i]);
		gtk_widget_grab_focus(GTK_WIDGET(row));
	}
}

static void settings_focus_left(GtkEventControllerFocus *focus,gpointer data) {
	(void)focus;
	setting_expanded(GPOINTER_TO_UINT(data),FALSE);
}

static GtkWidget *settings_choice_new(unsigned i,const char *name) {
	GtkWidget *choice=gtk_button_new();
	settings_choices[i]=choice;
	gtk_widget_add_css_class(choice,"coordinator-choice");
	gtk_widget_add_css_class(choice,"coordinator-setting-choice");
	gtk_accessible_update_property(GTK_ACCESSIBLE(choice),GTK_ACCESSIBLE_PROPERTY_LABEL,name,-1);
	gtk_widget_set_name(choice,i==SETTING_MODEL?"coordinator-model-choice":"coordinator-effort-choice");
	g_signal_connect(choice,"clicked",G_CALLBACK(settings_expand_clicked),GUINT_TO_POINTER(i));
	GtkWidget *face=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,6);
	GtkWidget *value=settings_labels[i]=gtk_label_new("");
	gtk_label_set_xalign(GTK_LABEL(value),0);
	gtk_label_set_ellipsize(GTK_LABEL(value),PANGO_ELLIPSIZE_END);
	gtk_widget_set_hexpand(value,TRUE);
	gtk_box_append(GTK_BOX(face),value);
	gtk_box_append(GTK_BOX(face),gtk_image_new_from_icon_name("pan-down-symbolic"));
	gtk_button_set_child(GTK_BUTTON(choice),face);

	GtkWidget *list=gtk_list_box_new();
	settings_list[i]=list;
	gtk_widget_add_css_class(list,"coordinator-choice-list");
	gtk_list_box_set_activate_on_single_click(GTK_LIST_BOX(list),TRUE);
	g_signal_connect(list,"row-activated",G_CALLBACK(settings_option_activated),GUINT_TO_POINTER(i));
	GtkWidget *scroll=gtk_scrolled_window_new();
	settings_scroll[i]=scroll;
	gtk_widget_add_css_class(scroll,"coordinator-settings-list");
	gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll),GTK_POLICY_NEVER,GTK_POLICY_AUTOMATIC);
	gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll),list);
	gtk_overlay_add_overlay(GTK_OVERLAY(pane),scroll);
	gtk_overlay_set_clip_overlay(GTK_OVERLAY(pane),scroll,TRUE);
	GtkEventController *focus=gtk_event_controller_focus_new();
	g_signal_connect(focus,"leave",G_CALLBACK(settings_focus_left),GUINT_TO_POINTER(i));
	gtk_widget_add_controller(scroll,focus);
	setting_expanded(i,FALSE);
	return choice;
}

static void apply_settings(GtkButton *button,gpointer unused) {
	(void)button;(void)unused;
	panelCoordinatorSettings((char *)settings_value(SETTING_MODEL),(char *)settings_value(SETTING_EFFORT),
		(char *)settings_value(SETTING_MODE),(char *)settings_value(SETTING_SPEED));
}

static void settings_advanced_toggled(GtkToggleButton *button,gpointer unused) {
	(void)unused;
	gboolean shown=gtk_toggle_button_get_active(button);
	gtk_widget_set_visible(settings_advanced,shown);
	analog_button_label(GTK_WIDGET(button),shown?"⌄  Advanced":"›  Advanced");
	gtk_accessible_update_state(GTK_ACCESSIBLE(button),GTK_ACCESSIBLE_STATE_EXPANDED,shown,-1);
}

static void draw_settings_card(GtkDrawingArea *area,cairo_t *cr,int width,int height,gpointer unused) {
	(void)area;(void)unused;
	const double l=.5,r=width-.5,t=.5,b=height-.5,c=7;
	cairo_move_to(cr,l+c,t);
	cairo_line_to(cr,r-c,t);
	cairo_line_to(cr,r,t+c);
	cairo_line_to(cr,r,b-c);
	cairo_line_to(cr,r-c,b);
	cairo_line_to(cr,l+c,b);
	cairo_line_to(cr,l,b-c);
	cairo_line_to(cr,l,t+c);
	cairo_close_path(cr);
	shell_ink(cr,shell_mix(shell.well,shell.glass,.55),1);
	cairo_fill_preserve(cr);
	shell_ink(cr,shell.edge,.65);
	cairo_set_line_width(cr,1);
	cairo_stroke(cr);
}

static void settings_row(GtkWidget *grid,GtkSizeGroup *labels,unsigned i,const char *name,const char *input_name) {
	GtkWidget *caption=make_label(name,"coordinator-settings-label");
	gtk_label_set_wrap(GTK_LABEL(caption),FALSE);
	gtk_size_group_add_widget(labels,caption);
	gtk_grid_attach(GTK_GRID(grid),caption,0,i%2,1,1);
	GtkWidget *controls=gtk_box_new(GTK_ORIENTATION_VERTICAL,4);
	gtk_widget_set_hexpand(controls,TRUE);
	gtk_grid_attach(GTK_GRID(grid),controls,1,i%2,1,1);
	gboolean choice=i<G_N_ELEMENTS(settings_choices);
	if(choice) gtk_box_append(GTK_BOX(controls),settings_choice_new(i,name));
	GtkWidget *input=settings_entries[i]=gtk_entry_new();
	gtk_widget_set_name(input,i==SETTING_MODEL?"coordinator-custom-model":i==SETTING_EFFORT?"coordinator-custom-effort":
		i==SETTING_MODE?"coordinator-setting-mode":"coordinator-setting-speed");
	gtk_entry_set_max_length(GTK_ENTRY(input),120);
	gtk_editable_set_width_chars(GTK_EDITABLE(input),8);
	gtk_entry_set_placeholder_text(GTK_ENTRY(input),choice?input_name:"Provider default");
	gtk_accessible_update_property(GTK_ACCESSIBLE(input),GTK_ACCESSIBLE_PROPERTY_LABEL,input_name,-1);
	gtk_box_append(GTK_BOX(controls),input);
	gtk_widget_set_visible(input,!choice);
}

static GtkWidget *settings_new(void) {
	GtkWidget *card=gtk_overlay_new();
	GtkWidget *back=gtk_drawing_area_new();
	gtk_widget_set_can_target(back,FALSE);
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(back),draw_settings_card,NULL,NULL);
	gtk_overlay_set_child(GTK_OVERLAY(card),back);
	GtkWidget *group=gtk_box_new(GTK_ORIENTATION_VERTICAL,6);
	gtk_widget_add_css_class(group,"coordinator-settings");
	gtk_overlay_add_overlay(GTK_OVERLAY(card),group);
	gtk_overlay_set_measure_overlay(GTK_OVERLAY(card),group,TRUE);
	GtkWidget *grid=gtk_grid_new();
	gtk_grid_set_column_spacing(GTK_GRID(grid),10);
	gtk_grid_set_row_spacing(GTK_GRID(grid),5);
	gtk_box_append(GTK_BOX(group),grid);
	settings_advanced=gtk_grid_new();
	gtk_grid_set_column_spacing(GTK_GRID(settings_advanced),10);
	gtk_grid_set_row_spacing(GTK_GRID(settings_advanced),5);
	gtk_box_append(GTK_BOX(group),settings_advanced);
	gtk_widget_set_visible(settings_advanced,FALSE);
	g_autoptr(GtkSizeGroup) labels=gtk_size_group_new(GTK_SIZE_GROUP_HORIZONTAL);
	settings_row(grid,labels,SETTING_MODEL,"Model","Custom model ID");
	settings_row(grid,labels,SETTING_EFFORT,"Effort","Custom effort");
	settings_row(settings_advanced,labels,SETTING_MODE,"Mode","Mode");
	settings_row(settings_advanced,labels,SETTING_SPEED,"Speed","Speed");
	settings_status=make_label("","coordinator-sender");
	gtk_label_set_max_width_chars(GTK_LABEL(settings_status),32);
	gtk_widget_set_visible(settings_status,FALSE);
	gtk_box_append(GTK_BOX(group),settings_status);
	GtkWidget *actions=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,4);
	gtk_widget_add_css_class(actions,"coordinator-settings-actions");
	settings_advanced_button=gtk_toggle_button_new_with_label("›  Advanced");
	gtk_widget_set_name(settings_advanced_button,"coordinator-advanced");
	analog_button_style(settings_advanced_button,6,4);
	gtk_accessible_update_property(GTK_ACCESSIBLE(settings_advanced_button),GTK_ACCESSIBLE_PROPERTY_LABEL,"Advanced",-1);
	gtk_accessible_update_state(GTK_ACCESSIBLE(settings_advanced_button),GTK_ACCESSIBLE_STATE_EXPANDED,FALSE,-1);
	g_signal_connect(settings_advanced_button,"toggled",G_CALLBACK(settings_advanced_toggled),NULL);
	gtk_box_append(GTK_BOX(actions),settings_advanced_button);
	GtkWidget *spacer=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,0);
	gtk_widget_set_hexpand(spacer,TRUE);
	gtk_box_append(GTK_BOX(actions),spacer);
	gtk_box_append(GTK_BOX(actions),button_new("Cancel","settings",""));
	GtkWidget *apply=gtk_button_new_with_label("Apply");
	if(shell.machined) home_mechanical_button(apply,TRUE);
	else analog_button_style(apply,8,4);
	g_signal_connect(apply,"clicked",G_CALLBACK(apply_settings),NULL);
	gtk_box_append(GTK_BOX(actions),apply);
	gtk_box_append(GTK_BOX(group),actions);
	return card;
}

static void completion_activated(GtkListBox *list,GtkListBoxRow *row,gpointer unused) {
	(void)list;(void)unused;
	completion_selected=gtk_list_box_row_get_index(row);
	gtk_label_set_text(GTK_LABEL(completion_label),completion_policies[completion_selected].label);
	completion_expanded(FALSE);
	gtk_widget_grab_focus(completion_button);
}

static void completion_clicked(GtkButton *button,gpointer unused) {
	(void)button;(void)unused;
	gboolean shown=!gtk_widget_get_visible(completion_list);
	completion_expanded(shown);
	if(!shown) return;
	GtkListBox *list=GTK_LIST_BOX(completion_list);
	GtkListBoxRow *row=gtk_list_box_get_row_at_index(list,completion_selected);
	gtk_list_box_select_row(list,row);
	gtk_widget_grab_focus(GTK_WIDGET(row));
}

static void completion_focus_left(GtkEventControllerFocus *focus,gpointer unused) {
	(void)focus;(void)unused;
	completion_expanded(FALSE);
}

static void comms_outside_press(GtkGestureClick *click,int count,double x,double y,gpointer unused) {
	(void)click;(void)count;(void)unused;
	GtkWidget *target=gtk_widget_pick(pane,x,y,GTK_PICK_DEFAULT);
	if(gtk_widget_get_visible(completion_list) &&
			(!target || (target!=completion && !gtk_widget_is_ancestor(target,completion))))
		coordinator_preview_close_choice();
	for(unsigned i=0;i<G_N_ELEMENTS(settings_scroll);i++) {
		if(!gtk_widget_get_visible(settings_scroll[i])) continue;
		if(!target || ((target!=settings_scroll[i] && !gtk_widget_is_ancestor(target,settings_scroll[i])) &&
				(target!=settings_choices[i] && !gtk_widget_is_ancestor(target,settings_choices[i]))))
			setting_expanded(i,FALSE);
	}
}

static GtkWidget *completion_new(void) {
	GtkWidget *group=gtk_box_new(GTK_ORIENTATION_VERTICAL,COMMS_ROW_GAP);
	gtk_widget_set_halign(group,GTK_ALIGN_START);
	// Keep the choices on the layer surface so opening them retains Comms focus.
	completion_list=gtk_list_box_new();
	gtk_widget_add_css_class(completion_list,"coordinator-choice-list");
	gtk_widget_add_css_class(completion_list,"coordinator-completion-list");
	for(guint i=0;i<G_N_ELEMENTS(completion_policies);i++) {
		GtkWidget *label=gtk_label_new(completion_policies[i].label);
		gtk_label_set_xalign(GTK_LABEL(label),0);
		gtk_list_box_append(GTK_LIST_BOX(completion_list),label);
		GtkListBoxRow *row=gtk_list_box_get_row_at_index(GTK_LIST_BOX(completion_list),i);
		g_autofree char *name=g_strdup_printf("coordinator-completion-%u",i);
		gtk_widget_set_name(GTK_WIDGET(row),name);
	}
	g_signal_connect(completion_list,"row-activated",G_CALLBACK(completion_activated),NULL);
	gtk_box_append(GTK_BOX(group),completion_list);

	completion_button=gtk_button_new();
	gtk_widget_set_name(completion_button,"coordinator-completion");
	gtk_widget_add_css_class(completion_button,"coordinator-completion");
	gtk_widget_add_css_class(completion_button,"coordinator-choice");
	gtk_widget_set_halign(completion_button,GTK_ALIGN_START);
	gtk_accessible_update_property(GTK_ACCESSIBLE(completion_button),GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,
		"Completion policy for the next goal",-1);
	GtkWidget *face=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,6);
	completion_label=gtk_label_new(completion_policies[0].label);
	gtk_box_append(GTK_BOX(face),completion_label);
	gtk_accessible_update_relation(GTK_ACCESSIBLE(completion_button),GTK_ACCESSIBLE_RELATION_LABELLED_BY,
		completion_label,NULL,-1);
	GtkWidget *arrow=gtk_image_new_from_icon_name("pan-down-symbolic");
	gtk_box_append(GTK_BOX(face),arrow);
	gtk_button_set_child(GTK_BUTTON(completion_button),face);
	g_signal_connect(completion_button,"clicked",G_CALLBACK(completion_clicked),NULL);
	gtk_box_append(GTK_BOX(group),completion_button);
	completion_expanded(FALSE);

	GtkEventController *focus=gtk_event_controller_focus_new();
	g_signal_connect(focus,"leave",G_CALLBACK(completion_focus_left),NULL);
	gtk_widget_add_controller(group,focus);
	GtkGesture *outside=gtk_gesture_click_new();
	gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(outside),GTK_PHASE_CAPTURE);
	g_signal_connect(outside,"pressed",G_CALLBACK(comms_outside_press),NULL);
	gtk_widget_add_controller(pane,GTK_EVENT_CONTROLLER(outside));
	return group;
}

static void slide_finished(void) {
	slide_progress=comms_open?1.:0.;
	if(comms_open) gtk_widget_queue_allocate(slide);
	else gtk_widget_set_visible(slide,FALSE);
	region_changed();
}

static gboolean slide_frame(GtkWidget *widget,GdkFrameClock *clock,gpointer unused) {
	(void)unused;
	const double target=comms_open?1.:0.;
	const double duration=200000.*fabs(target-slide_from);
	const double t=duration>0.?CLAMP((gdk_frame_clock_get_frame_time(clock)-slide_started)/duration,0.,1.):1.;
	if(t>=1.) {
		slide_tick=0;
		slide_finished();
		return G_SOURCE_REMOVE;
	}
	const double remaining=1.-t;
	slide_progress=target+(slide_from-target)*remaining*remaining*remaining;
	gtk_widget_queue_allocate(widget);
	return G_SOURCE_CONTINUE;
}

static void slide_to(gboolean open) {
	comms_open=open;
	gboolean animate=FALSE;
	g_object_get(gtk_widget_get_settings(slide),"gtk-enable-animations",&animate,NULL);
	if(open) gtk_widget_set_visible(slide,TRUE);
	if(!split_mode || !animate) {
		if(slide_tick) gtk_widget_remove_tick_callback(slide,slide_tick);
		slide_tick=0;
		slide_finished();
		return;
	}
	slide_from=slide_progress;
	slide_started=g_get_monotonic_time();
	if(!slide_tick) slide_tick=gtk_widget_add_tick_callback(slide,slide_frame,NULL,NULL);
}

void coordinator_preview_init(GtkOverlay *root,void (*close)(void),void (*open)(void),void (*region)(void)) {
	if(!g_getenv("MOTHERSHIP_COORDINATOR_PREVIEW")) return;
	close_pane=close;
	open_pane=open;
	region_changed=region;
	slide=g_object_new(comms_slide_get_type(),NULL);
	pane=gtk_overlay_new();
	g_signal_connect(pane,"get-child-position",G_CALLBACK(position_settings_list),NULL);
	gtk_widget_set_focusable(pane,TRUE);
	gtk_overlay_set_child(GTK_OVERLAY(pane),surface_new(16));

	GtkWidget *content=gtk_box_new(GTK_ORIENTATION_VERTICAL,COMMS_SECTION_GAP);
	gtk_widget_add_css_class(content,"coordinator-content");
	if(shell.machined) gtk_widget_add_css_class(content,"comms-case");
	gtk_overlay_add_overlay(GTK_OVERLAY(pane),content);
	gtk_overlay_set_measure_overlay(GTK_OVERLAY(pane),content,TRUE);

	GtkWidget *head=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,10);
	case_head=head;
	gtk_box_append(GTK_BOX(content),head);
	GtkWidget *insignia=gtk_drawing_area_new();
	gtk_widget_set_size_request(insignia,42,42);
	gtk_widget_set_valign(insignia,GTK_ALIGN_CENTER);
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(insignia),draw_insignia,NULL,NULL);
	gtk_widget_set_visible(insignia,!shell.machined);
	gtk_box_append(GTK_BOX(head),insignia);
	// On the plate the title leads and the scope follows it on one line.
	GtkWidget *titles=gtk_box_new(shell.machined?GTK_ORIENTATION_HORIZONTAL:GTK_ORIENTATION_VERTICAL,shell.machined?10:1);
	gtk_widget_set_hexpand(titles,TRUE);
	gtk_box_append(GTK_BOX(head),titles);
	scope_label=make_label("Mothership","coordinator-meta");
	gtk_box_append(GTK_BOX(titles),scope_label);
	title_label=make_label("Comms","coordinator-title");
	gtk_label_set_wrap(GTK_LABEL(title_label),FALSE);
	gtk_label_set_ellipsize(GTK_LABEL(title_label),PANGO_ELLIPSIZE_END);
	gtk_label_set_wrap(GTK_LABEL(scope_label),FALSE);
	gtk_label_set_ellipsize(GTK_LABEL(scope_label),PANGO_ELLIPSIZE_END);
	gtk_widget_add_css_class(title_label,"shell-system-title");
	if(shell.machined) {
		gtk_box_prepend(GTK_BOX(titles),title_label);
		gtk_label_set_width_chars(GTK_LABEL(title_label),5);
		gtk_widget_set_hexpand(scope_label,TRUE);
		gtk_widget_set_valign(title_label,GTK_ALIGN_CENTER);
		gtk_widget_set_valign(scope_label,GTK_ALIGN_CENTER);
		GtkWidget *rule=gtk_separator_new(GTK_ORIENTATION_VERTICAL);
		gtk_widget_set_valign(rule,GTK_ALIGN_CENTER);
		gtk_widget_set_size_request(rule,1,18);
		gtk_box_insert_child_after(GTK_BOX(titles),rule,title_label);
	} else gtk_box_append(GTK_BOX(titles),title_label);
	GtkWidget *close_button=gtk_button_new_with_label("‹|");
	gtk_widget_set_name(close_button,"coordinator-close");
	if(shell.machined) home_mechanical_button(close_button,FALSE);
	else analog_button_style(close_button,8,4);
	gtk_widget_set_valign(close_button,GTK_ALIGN_CENTER);
	gtk_accessible_update_property(GTK_ACCESSIBLE(close_button),GTK_ACCESSIBLE_PROPERTY_LABEL,"Close Comms",
		GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,"Escape",-1);
	g_signal_connect(close_button,"clicked",G_CALLBACK(close_clicked),NULL);
	gtk_box_append(GTK_BOX(head),close_button);

	GtkWidget *provider_bar=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,COMMS_SECTION_GAP);
	provider=button_new("Simulated provider","provider-options","");
	gtk_box_append(GTK_BOX(provider_bar),provider);
	provider_settings=button_new("Options","settings","");
	gtk_accessible_update_property(GTK_ACCESSIBLE(provider_settings),GTK_ACCESSIBLE_PROPERTY_LABEL,"Options",-1);
	gtk_widget_set_visible(provider_settings,FALSE);
	gtk_box_append(GTK_BOX(provider_bar),provider_settings);
	gtk_box_append(GTK_BOX(content),provider_bar);
	provider_options=gtk_box_new(GTK_ORIENTATION_VERTICAL,COMMS_ROW_GAP);
	gtk_widget_set_halign(provider_options,GTK_ALIGN_START);
	gtk_box_append(GTK_BOX(content),provider_options);
	gtk_widget_set_visible(provider_options,FALSE);
	settings_form=settings_new();
	gtk_widget_set_visible(settings_form,FALSE);
	gtk_box_append(GTK_BOX(content),settings_form);
	work_button=button_new("Assignments","list","");
	gtk_widget_set_halign(work_button,GTK_ALIGN_START);
	gtk_box_append(GTK_BOX(content),work_button);
	gtk_widget_add_css_class(head,shell.machined?"case-head":"coordinator-rule");

	scroll=scroll_new(&body,6);
	gtk_box_append(GTK_BOX(content),scroll);

	delegation=gtk_box_new(GTK_ORIENTATION_VERTICAL,5);
	gtk_widget_add_css_class(delegation,"coordinator-rule");
	gtk_box_append(GTK_BOX(delegation),make_label("Delegated","coordinator-meta"));
	GtkWidget *delegation_scroll=scroll_new(&delegation_body,COMMS_ROW_GAP);
	gtk_widget_set_vexpand(delegation_scroll,FALSE);
	gtk_scrolled_window_set_max_content_height(GTK_SCROLLED_WINDOW(delegation_scroll),108);
	gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(delegation_scroll),TRUE);
	gtk_box_append(GTK_BOX(delegation),delegation_scroll);
	gtk_box_append(GTK_BOX(content),delegation);

	decision_bar=gtk_box_new(GTK_ORIENTATION_VERTICAL,COMMS_ROW_GAP);
	gtk_box_append(GTK_BOX(content),decision_bar);
	composer=gtk_box_new(GTK_ORIENTATION_VERTICAL,COMMS_ROW_GAP);
	gtk_box_append(GTK_BOX(content),composer);
	completion=completion_new();
	gtk_box_append(GTK_BOX(composer),completion);
	GtkWidget *input_row=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,6);
	gtk_widget_add_css_class(input_row,"home-slash");
	gtk_widget_add_css_class(input_row,"coordinator-composer");
	gtk_box_append(GTK_BOX(composer),input_row);
	entry=gtk_entry_new();
	gtk_widget_set_name(entry,"coordinator-entry");
	gtk_widget_set_hexpand(entry,TRUE);
	gtk_entry_set_max_length(GTK_ENTRY(entry),200);
	g_signal_connect(entry,"activate",G_CALLBACK(enter_objective),NULL);
	GtkEditable *inner=gtk_editable_get_delegate(GTK_EDITABLE(entry));
	if(GTK_IS_TEXT(inner)) g_signal_connect(inner,"preedit-changed",G_CALLBACK(preedit_changed),NULL);
	gtk_box_append(GTK_BOX(input_row),entry);
	send_button=gtk_button_new_with_label("Send");
	send_label=gtk_button_get_child(GTK_BUTTON(send_button));
	if(shell.machined) home_mechanical_button(send_button,TRUE);
	else analog_button_style(send_button,10,4);
	gtk_widget_set_name(send_button,"coordinator-send");
	g_signal_connect(send_button,"clicked",G_CALLBACK(send_clicked),NULL);
	gtk_box_append(GTK_BOX(input_row),send_button);
	gtk_widget_set_parent(pane,slide);
	gtk_widget_set_visible(slide,FALSE);
	gtk_overlay_add_overlay(root,slide);

	detail=gtk_overlay_new();
	gtk_widget_set_halign(detail,GTK_ALIGN_START);
	gtk_widget_set_valign(detail,GTK_ALIGN_START);
	gtk_overlay_set_child(GTK_OVERLAY(detail),surface_new(12));
	GtkWidget *detail_content=gtk_box_new(GTK_ORIENTATION_VERTICAL,COMMS_SECTION_GAP);
	gtk_widget_add_css_class(detail_content,"coordinator-content");
	gtk_overlay_add_overlay(GTK_OVERLAY(detail),detail_content);
	gtk_overlay_set_measure_overlay(GTK_OVERLAY(detail),detail_content,TRUE);
	GtkWidget *detail_head=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,6);
	GtkWidget *detail_titles=gtk_box_new(GTK_ORIENTATION_VERTICAL,2);
	gtk_widget_set_hexpand(detail_titles,TRUE);
	detail_status=make_label("","coordinator-meta");
	detail_title=make_label("","shell-system-title");
	gtk_box_append(GTK_BOX(detail_titles),detail_status);
	gtk_box_append(GTK_BOX(detail_titles),detail_title);
	gtk_box_append(GTK_BOX(detail_head),detail_titles);
	GtkWidget *detail_close=button_new("×","close-detail","");
	gtk_widget_set_valign(detail_close,GTK_ALIGN_CENTER);
	gtk_accessible_update_property(GTK_ACCESSIBLE(detail_close),GTK_ACCESSIBLE_PROPERTY_LABEL,"Close ship detail",-1);
	gtk_box_append(GTK_BOX(detail_head),detail_close);
	gtk_box_append(GTK_BOX(detail_content),detail_head);
	GtkWidget *detail_scroll=scroll_new(&detail_body,7);
	gtk_box_append(GTK_BOX(detail_content),detail_scroll);
	gtk_widget_set_visible(detail,FALSE);
	gtk_overlay_add_overlay(root,detail);

	opener=gtk_button_new_with_label("C  Comms");
	gtk_widget_set_name(opener,"coordinator-opener");
	analog_button_style(opener,8,4);
	gtk_widget_set_halign(opener,GTK_ALIGN_START);
	gtk_widget_set_valign(opener,GTK_ALIGN_START);
	g_signal_connect(opener,"clicked",G_CALLBACK(open_clicked),NULL);
	gtk_widget_set_visible(opener,FALSE);
	gtk_overlay_add_overlay(root,opener);
}

void coordinator_preview_layout(int width,int height,int x,int y,int right,int bottom,gboolean split) {
	if(!pane) return;
	gboolean reflow=split_mode!=split && coordinator_preview_visible();
	split_mode=split;
	int pane_w=split?MIN(MAX(1,(right-x)-160),CLAMP((int)(width*.32),330,445)):MIN(600,MAX(1,width-32));
	int pane_h=split?MAX(1,bottom-y):MIN(500,MAX(1,height-145));
	gtk_widget_set_halign(slide,split?GTK_ALIGN_START:GTK_ALIGN_CENTER);
	gtk_widget_set_valign(slide,split?GTK_ALIGN_START:GTK_ALIGN_END);
	gtk_widget_set_margin_start(slide,split?x:0);
	gtk_widget_set_margin_top(slide,split?y:0);
	gtk_widget_set_margin_bottom(slide,split?0:height-bottom);
	gtk_widget_set_size_request(pane,pane_w,pane_h);
	if(!split && slide_tick) slide_to(comms_open);
	reserved=split?x+pane_w+14:0;
	detail_left=reserved+4;
	detail_top=y;
	detail_right=right;
	detail_bottom=bottom;
	detail_w=CLAMP((right-detail_left)*.68,230,344);
	detail_h=CLAMP((bottom-y)*.43,160,284);
	gtk_widget_set_size_request(detail,detail_w,detail_compact?124:detail_h);
	gtk_widget_set_margin_start(opener,x);
	gtk_widget_set_margin_top(opener,y);
	if(reflow) panelCoordinatorLayoutChanged();
}

GtkWidget *coordinator_preview_widget(void) {return slide;}
GtkWidget *coordinator_preview_detail_widget(void) {return detail;}
GtkWidget *coordinator_preview_opener_widget(void) {return opener;}
int coordinator_preview_reserved(void) {return split_mode && coordinator_preview_visible()?reserved:0;}

void coordinator_preview_opener(gboolean visible) {
	if(opener) gtk_widget_set_visible(opener,visible);
}

void coordinator_preview_position_detail(const char *node) {
	if(!detail || !gtk_widget_get_visible(detail)) return;
	int left,top,height=detail_compact?124:detail_h;
	if(!map_hud_place_contact_detail(node,detail_w,height,detail_left,detail_top,detail_right,detail_bottom,&left,&top)) {
		left=MAX(detail_left,detail_right-detail_w);
		top=MAX(detail_top,detail_bottom-height);
	}
	if(gtk_widget_get_margin_start(detail)==left && gtk_widget_get_margin_top(detail)==top) return;
	gtk_widget_set_margin_start(detail,left);
	gtk_widget_set_margin_top(detail,top);
	region_changed();
}

gboolean coordinator_preview_visible(void) {return comms_open;}
gboolean coordinator_preview_composing(void) {return composing;}

gboolean panel_coordinator_present(void) {
	if(!coordinator_preview_visible() && open_pane) open_pane();
	return coordinator_preview_visible();
}

gboolean coordinator_preview_show(const char *prefill) {
	if(!pane) return FALSE;
	slide_to(TRUE);
	panelCoordinatorOpen((char *)prefill);
	return TRUE;
}

gboolean coordinator_preview_hide(void) {
	if(!coordinator_preview_visible()) return FALSE;
	composing=FALSE;
	completion_expanded(FALSE);
	for(unsigned i=0;i<G_N_ELEMENTS(settings_scroll);i++) setting_expanded(i,FALSE);
	gtk_widget_set_visible(detail,FALSE);
	slide_to(FALSE);
	panelCoordinatorClosed();
	return TRUE;
}

static void remember_focus(void) {
	g_clear_pointer(&prior_focus,g_free);
	GtkRoot *root=gtk_widget_get_root(pane);
	GtkWidget *focused=root?gtk_root_get_focus(root):NULL;
	focus_outside=focused && focused!=pane && !gtk_widget_is_ancestor(focused,pane) &&
		focused!=detail && !gtk_widget_is_ancestor(focused,detail);
	for(GtkWidget *w=focused;w && w!=pane;w=gtk_widget_get_parent(w)) {
		if(g_str_has_prefix(gtk_widget_get_name(w),"coordinator-")) {
			prior_focus=g_strdup(gtk_widget_get_name(w));
			break;
		}
	}
}

static void clear_box(GtkWidget *box) {
	GtkWidget *child;
	while((child=gtk_widget_get_first_child(box))) gtk_box_remove(GTK_BOX(box),child);
}

void coordinator_preview_begin(const char *scope,const char *draft_key,gboolean home,gboolean follow) {
	remember_focus();
	GtkAdjustment *adj=gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(scroll));
	prior_scroll=gtk_adjustment_get_value(adj);
	was_at_tail=gtk_adjustment_get_upper(adj)-gtk_adjustment_get_page_size(adj)-prior_scroll<32;
	follow_thread=follow;
	clear_box(body);
	clear_box(delegation_body);
	clear_box(decision_bar);
	gtk_widget_set_visible(decision_bar,FALSE);
	current_body=body;
	actions=first=NULL;
	gtk_label_set_text(GTK_LABEL(title_label),home?"Comms":"Ship agent");
	gtk_label_set_text(GTK_LABEL(scope_label),home?"Mothership":scope);
	if(g_strcmp0(draft_scope,draft_key)!=0) {
		if(!drafts) drafts=g_hash_table_new_full(g_str_hash,g_str_equal,g_free,g_free);
		const char *text=gtk_editable_get_text(GTK_EDITABLE(entry));
		if(draft_scope && *text) g_hash_table_replace(drafts,g_strdup(draft_scope),g_strdup(text));
		else if(draft_scope) g_hash_table_remove(drafts,draft_scope);
		g_free(draft_scope);
		draft_scope=g_strdup(draft_key);
		const char *draft=g_hash_table_lookup(drafts,draft_scope);
		gtk_editable_set_text(GTK_EDITABLE(entry),draft?draft:"");
		gtk_editable_set_position(GTK_EDITABLE(entry),-1);
	}
	gtk_widget_set_visible(work_button,!home);
	analog_button_on(work_button,!follow);
	gtk_widget_set_visible(delegation,FALSE);
}

void coordinator_preview_left(void) {
	current_body=body;
	actions=NULL;
}

void coordinator_preview_delegations(gboolean show) {
	gtk_widget_set_visible(delegation,show);
	current_body=show?delegation_body:body;
	actions=NULL;
}

void coordinator_preview_detail(const char *title,const char *status,gboolean compact,gboolean attention) {
	gboolean show=split_mode && title && *title;
	gtk_label_set_text(GTK_LABEL(detail_title),title?title:"");
	if(gtk_widget_get_visible(detail)!=show) {
		gtk_widget_set_visible(detail,show);
		region_changed();
	}
	if(!show) return;
	if(detail_compact!=compact) region_changed();
	detail_compact=compact;
	gtk_widget_set_size_request(detail,detail_w,detail_compact?124:detail_h);
	gtk_label_set_text(GTK_LABEL(detail_status),status);
	if(attention) gtk_widget_add_css_class(detail_status,"coordinator-attention");
	else gtk_widget_remove_css_class(detail_status,"coordinator-attention");
	clear_box(detail_body);
	current_body=detail_body;
	actions=NULL;
}

void coordinator_preview_provider(const char *label,gboolean selectable,gboolean busy,gboolean real,gboolean options) {
	analog_button_label(provider,label);
	gtk_widget_set_sensitive(provider,selectable && !busy);
	gtk_widget_set_visible(provider,selectable || !real);
	gtk_widget_set_visible(provider_settings,selectable && options);
	gtk_widget_set_sensitive(provider_settings,!busy);
	gtk_entry_set_max_length(GTK_ENTRY(entry),real?4000:200);
}

void coordinator_preview_provider_options(gboolean show) {
	clear_box(provider_options);
	gtk_widget_set_visible(provider_options,show);
	if(show) current_body=provider_options;
	actions=NULL;
}

static void configure_settings(const char *model,const char *effort) {
	set_setting_choices(SETTING_MODEL,model,"");
	set_setting_choices(SETTING_EFFORT,effort,model);
}

void coordinator_preview_catalog_begin(void) {
	g_clear_pointer(&settings_catalog,g_ptr_array_unref);
	settings_catalog=g_ptr_array_new_with_free_func(catalog_model_free);
}

void coordinator_preview_catalog_model(const char *id,const char *label,const char *efforts,
		const char *default_effort,gboolean is_default) {
	CatalogModel *model=g_new0(CatalogModel,1);
	model->id=g_strdup(id);
	model->label=g_strdup(label);
	model->efforts=g_strsplit(efforts,",",-1);
	model->default_effort=g_strdup(default_effort);
	model->is_default=is_default;
	g_ptr_array_add(settings_catalog,model);
}

void coordinator_preview_catalog_status(const char *text) {
	gtk_label_set_text(GTK_LABEL(settings_status),text);
	gtk_widget_set_visible(settings_status,*text!='\0');
}

void coordinator_preview_catalog_finish(void) {
	g_autofree char *model=g_strdup(settings_value(SETTING_MODEL));
	g_autofree char *effort=g_strdup(settings_value(SETTING_EFFORT));
	gboolean show_custom[G_N_ELEMENTS(settings_choices)];
	for(unsigned i=0;i<G_N_ELEMENTS(settings_choices);i++)
		show_custom[i]=gtk_widget_get_visible(settings_entries[i]) && !*settings_value(i);
	configure_settings(model,effort);
	for(unsigned i=0;i<G_N_ELEMENTS(settings_choices);i++)
		if(show_custom[i]) select_setting(i,settings_values[i]->len-1);
}

void coordinator_preview_settings(gboolean show,gboolean reset,const char *model,const char *effort,
		const char *mode,const char *speed) {
	gboolean opened=show && !gtk_widget_get_visible(settings_form);
	gtk_widget_set_visible(settings_form,show);
	analog_button_on(provider_settings,show);
	analog_button_label(provider_settings,show?"⌄  Options":"›  Options");
	if(!show || reset) {
		for(unsigned i=0;i<G_N_ELEMENTS(settings_choices);i++) setting_expanded(i,FALSE);
	}
	if(opened || reset) gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(settings_advanced_button),FALSE);
	if(!show || !reset) return;
	configure_settings(model,effort);
	gtk_editable_set_text(GTK_EDITABLE(settings_entries[SETTING_MODE]),mode);
	gtk_editable_set_text(GTK_EDITABLE(settings_entries[SETTING_SPEED]),speed);
}

void coordinator_preview_line(const char *text,const char *style) {
	actions=NULL;
	gtk_box_append(GTK_BOX(current_body),make_label(text,style));
}

void coordinator_preview_excerpt(const char *text) {
	GtkWidget *label=make_label(text,"coordinator-message");
	gtk_label_set_selectable(GTK_LABEL(label),TRUE);
	actions=NULL;
	gtk_box_append(GTK_BOX(current_body),label);
}

GdkTexture *coordinator_file_texture(const guchar *pixels,int width,int height,int stride) {
	g_autoptr(GBytes) bytes=g_bytes_new(pixels,(gsize)stride*height);
	return gdk_memory_texture_new(width,height,GDK_MEMORY_R8G8B8A8,bytes,stride);
}

static GtkWidget *file_view(GtkWidget *child,gboolean horizontal) {
	GtkWidget *view=gtk_scrolled_window_new();
	gtk_widget_add_css_class(view,"notification-log-scroll");
	gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(view),horizontal?GTK_POLICY_AUTOMATIC:GTK_POLICY_NEVER,GTK_POLICY_AUTOMATIC);
	gtk_scrolled_window_set_min_content_height(GTK_SCROLLED_WINDOW(view),140);
	gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(view),child);
	return g_object_ref_sink(view);
}

GtkWidget *coordinator_file_text_new(const char *text) {
	GtkWidget *reader=gtk_text_view_new();
	gtk_widget_set_name(reader,"coordinator-file-reader");
	gtk_widget_add_css_class(reader,"coordinator-file-text");
	gtk_accessible_update_property(GTK_ACCESSIBLE(reader),GTK_ACCESSIBLE_PROPERTY_LABEL,"Returned file contents",-1);
	gtk_text_view_set_editable(GTK_TEXT_VIEW(reader),FALSE);
	gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(reader),GTK_WRAP_WORD_CHAR);
	gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(reader)),text,-1);
	return file_view(reader,FALSE);
}

GtkWidget *coordinator_file_image_new(GdkTexture *texture,gboolean full_size) {
	GtkWidget *picture=gtk_picture_new_for_paintable(GDK_PAINTABLE(texture));
	gtk_picture_set_alternative_text(GTK_PICTURE(picture),"Image returned by this attempt");
	gtk_picture_set_can_shrink(GTK_PICTURE(picture),!full_size);
	gtk_picture_set_content_fit(GTK_PICTURE(picture),GTK_CONTENT_FIT_CONTAIN);
	if(!full_size) {
		// Measure the viewport independently of the image's intrinsic dimensions.
		GtkWidget *frame=gtk_overlay_new(),*space=gtk_drawing_area_new();
		gtk_widget_set_size_request(space,-1,MAX(140,detail_h*2/3));
		gtk_overlay_set_child(GTK_OVERLAY(frame),space);
		gtk_overlay_add_overlay(GTK_OVERLAY(frame),picture);
		gtk_picture_set_content_fit(GTK_PICTURE(picture),GTK_CONTENT_FIT_SCALE_DOWN);
		return g_object_ref_sink(frame);
	}
	gtk_widget_set_halign(picture,GTK_ALIGN_START);
	gtk_widget_set_valign(picture,GTK_ALIGN_START);
	gtk_widget_set_size_request(picture,gdk_texture_get_width(texture),gdk_texture_get_height(texture));
	return file_view(picture,TRUE);
}

void coordinator_file_mount(GtkWidget *widget) {
	GtkWidget *parent=gtk_widget_get_parent(widget);
	if(parent==current_body) return;
	if(parent) gtk_box_remove(GTK_BOX(parent),widget);
	actions=NULL;
	gtk_box_append(GTK_BOX(current_body),widget);
}

void coordinator_preview_question(const char *text) {
	GtkWidget *question_scroll=gtk_scrolled_window_new();
	gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(question_scroll),GTK_POLICY_NEVER,GTK_POLICY_AUTOMATIC);
	gtk_scrolled_window_set_max_content_height(GTK_SCROLLED_WINDOW(question_scroll),64);
	gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(question_scroll),TRUE);
	gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(question_scroll),make_label(text,"coordinator-message"));
	gtk_box_append(GTK_BOX(current_body),question_scroll);
	actions=NULL;
}

void coordinator_preview_message(const char *sender,const char *time,const char *text,const char *style) {
	g_autofree char *label=g_strdup_printf("%s · %s",sender,time);
	coordinator_preview_line(label,style);
	coordinator_preview_line(text,"coordinator-message");
}

void coordinator_preview_decision(gboolean show) {
	gtk_widget_set_visible(decision_bar,show);
	current_body=show?decision_bar:body;
	actions=NULL;
}

const char *coordinator_preview_completion(void) {
	return completion_policies[completion_selected].value;
}

void coordinator_preview_composer(const char *mode,const char *hint,const char *send,gboolean enabled) {
	gboolean shown=mode && *mode;
	gboolean show_completion=g_strcmp0(mode,"say")==0;
	if(!show_completion) completion_expanded(FALSE);
	gtk_widget_set_visible(completion,show_completion);
	gtk_widget_set_visible(composer,shown);
	if(!shown) return;
	gtk_widget_set_sensitive(send_button,enabled);
	gtk_widget_set_sensitive(entry,TRUE);
	gtk_label_set_text(GTK_LABEL(send_label),send);
	gtk_accessible_update_property(GTK_ACCESSIBLE(send_button),GTK_ACCESSIBLE_PROPERTY_LABEL,send,-1);
	const char *previous=g_object_get_data(G_OBJECT(entry),"coordinator-mode");
	if(g_strcmp0(previous,mode)!=0) {
		g_object_set_data_full(G_OBJECT(entry),"coordinator-mode",g_strdup(mode),g_free);
	}
	gtk_entry_set_placeholder_text(GTK_ENTRY(entry),hint);
	gtk_accessible_update_property(GTK_ACCESSIBLE(entry),GTK_ACCESSIBLE_PROPERTY_LABEL,hint,-1);
}

void coordinator_preview_clear_entry(const char *submitted) {
	if(g_strcmp0(gtk_editable_get_text(GTK_EDITABLE(entry)),submitted)==0)
		gtk_editable_set_text(GTK_EDITABLE(entry),"");
}

void coordinator_preview_restore_entry(const char *submitted) {
	if(!*gtk_editable_get_text(GTK_EDITABLE(entry))) {
		gtk_editable_set_text(GTK_EDITABLE(entry),submitted);
		gtk_editable_set_position(GTK_EDITABLE(entry),-1);
	}
}

void coordinator_preview_set_entry(const char *text) {
	gtk_editable_set_text(GTK_EDITABLE(entry),text);
	gtk_editable_set_position(GTK_EDITABLE(entry),-1);
	gtk_widget_grab_focus(entry);
}

void coordinator_preview_actions(void) {
	actions=gtk_flow_box_new();
	gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(actions),GTK_SELECTION_NONE);
	gtk_flow_box_set_column_spacing(GTK_FLOW_BOX(actions),6);
	gtk_flow_box_set_row_spacing(GTK_FLOW_BOX(actions),4);
	gtk_widget_set_halign(actions,GTK_ALIGN_START);
	gtk_box_append(GTK_BOX(current_body),actions);
}

void coordinator_preview_button(const char *text,const char *action,const char *value) {
	GtkWidget *button=button_new(text,action,value);
	if(!first) first=button;
	if(current_body==delegation_body) {
		gtk_widget_add_css_class(button,"coordinator-delegation");
		gtk_widget_set_halign(button,GTK_ALIGN_FILL);
		gtk_box_append(GTK_BOX(current_body),button);
	} else if(current_body==provider_options) {
		gtk_box_append(GTK_BOX(current_body),button);
	} else {
		if(!actions) coordinator_preview_actions();
		gtk_flow_box_append(GTK_FLOW_BOX(actions),button);
	}
}

static GtkWidget *find_named(GtkWidget *widget,const char *name) {
	if(!name) return NULL;
	if(g_strcmp0(gtk_widget_get_name(widget),name)==0) return widget;
	for(GtkWidget *child=gtk_widget_get_first_child(widget);child;child=gtk_widget_get_next_sibling(child)) {
		GtkWidget *found=find_named(child,name);
		if(found) return found;
	}
	return NULL;
}

void coordinator_preview_focus_action(const char *action,const char *value) {
	g_autofree char *name=g_strdup_printf("coordinator-%s-%s",action,value);
	GtkWidget *target=gtk_widget_get_visible(detail)?find_named(detail,name):NULL;
	if(!target) target=find_named(pane,name);
	if(target) gtk_widget_grab_focus(target);
}

static gboolean scroll_to_tail(gpointer unused) {
	(void)unused;
	scroll_pending=0;
	GtkAdjustment *adjustment=gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(scroll));
	gtk_adjustment_set_value(adjustment,gtk_adjustment_get_upper(adjustment)-gtk_adjustment_get_page_size(adjustment));
	return G_SOURCE_REMOVE;
}

void coordinator_preview_finish(gboolean transfer_focus) {
	GtkRoot *root=gtk_widget_get_root(pane);
	GtkWidget *focused=root?gtk_root_get_focus(root):NULL;
	GtkWidget *next=transfer_focus?NULL:find_named(pane,prior_focus);
	if(!next && !transfer_focus && gtk_widget_get_visible(detail)) next=find_named(detail,prior_focus);
	if(!next && focused && gtk_widget_get_visible(settings_form) && gtk_widget_is_ancestor(focused,settings_form))
		next=focused;
	for(unsigned i=0;!next && focused && i<G_N_ELEMENTS(settings_scroll);i++)
		if(gtk_widget_get_visible(settings_scroll[i]) && gtk_widget_is_ancestor(focused,settings_scroll[i]))
			next=focused;
	if(!next || !gtk_widget_get_mapped(next))
		next=follow_thread?entry:first?first:work_button;
	if((transfer_focus || !focus_outside) && focused!=next && (!focused || !gtk_widget_is_ancestor(focused,next))) {
		if(next==entry) gtk_entry_grab_focus_without_selecting(GTK_ENTRY(entry));
		else gtk_widget_grab_focus(next);
	}
	GtkAdjustment *adjustment=gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(scroll));
	if(follow_thread && (transfer_focus || was_at_tail)) {
		if(!scroll_pending) scroll_pending=g_timeout_add(35,scroll_to_tail,NULL);
	} else {
		gtk_adjustment_set_value(adjustment,transfer_focus?0:prior_scroll);
	}
	g_clear_pointer(&prior_focus,g_free);
}
