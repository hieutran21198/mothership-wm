//go:build linux && cgo && panel

#include "goal-map.h"
#include "analog-button.h"
#include "analog-glass.h"

extern void panelCoordinatorAction(char *,char *);
static GtkWidget *card,*body,*title_button,*title_label,*status_label,*list_button,*list_label,*scroll,*rows;
static void (*relayout)(void);
static gboolean available,expanded;
static char *restore_action,*restore_value;

static void activate(GtkButton *button,gpointer unused) {
	(void)unused;
	// A handler can synchronously replace the clicked row.
	g_autofree char *action=g_strdup(g_object_get_data(G_OBJECT(button),"goal-action"));
	g_autofree char *value=g_strdup(g_object_get_data(G_OBJECT(button),"goal-value"));
	panelCoordinatorAction(action,value);
}
static GtkWidget *make_button(const char *action,const char *value,GtkWidget *child) {
	GtkWidget *button=gtk_button_new();
	gtk_button_set_child(GTK_BUTTON(button),child);
	analog_button_style(button,6,3);
	g_object_set_data_full(G_OBJECT(button),"goal-action",g_strdup(action),g_free);
	g_object_set_data_full(G_OBJECT(button),"goal-value",g_strdup(value),g_free);
	g_signal_connect(button,"clicked",G_CALLBACK(activate),NULL);
	return button;
}
static GtkWidget *label_new(void) {
	GtkWidget *label=gtk_label_new(NULL);
	gtk_label_set_xalign(GTK_LABEL(label),0);
	gtk_label_set_single_line_mode(GTK_LABEL(label),TRUE);
	gtk_label_set_lines(GTK_LABEL(label),1);
	gtk_label_set_ellipsize(GTK_LABEL(label),PANGO_ELLIPSIZE_END);
	gtk_label_set_width_chars(GTK_LABEL(label),1);
	gtk_label_set_max_width_chars(GTK_LABEL(label),1);
	gtk_widget_set_hexpand(label,TRUE);
	return label;
}
void goal_map_init(GtkOverlay *root,void (*layout)(void)) {
	relayout=layout;
	card=gtk_overlay_new();
	gtk_widget_set_halign(card,GTK_ALIGN_START);
	gtk_widget_set_valign(card,GTK_ALIGN_START);
	gtk_widget_set_overflow(card,GTK_OVERFLOW_HIDDEN);
	gtk_overlay_set_child(GTK_OVERLAY(card),analog_glass_new());
	body=gtk_box_new(GTK_ORIENTATION_VERTICAL,2);
	gtk_widget_add_css_class(body,"goal-map");
	gtk_overlay_add_overlay(GTK_OVERLAY(card),body);
	gtk_overlay_set_measure_overlay(GTK_OVERLAY(card),body,TRUE);

	GtkWidget *head=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,4);
	GtkWidget *text=gtk_box_new(GTK_ORIENTATION_VERTICAL,1);
	title_label=label_new();
	status_label=label_new();
	gtk_widget_add_css_class(title_label,"notification-title");
	gtk_widget_add_css_class(status_label,"goal-map-status");
	gtk_box_append(GTK_BOX(text),title_label);
	gtk_box_append(GTK_BOX(text),status_label);
	title_button=make_button("map-members","",text);
	gtk_widget_set_hexpand(title_button,TRUE);
	gtk_box_append(GTK_BOX(head),title_button);
	list_label=gtk_label_new("Goals");
	list_button=make_button("map-goals","",list_label);
	gtk_widget_set_valign(list_button,GTK_ALIGN_CENTER);
	gtk_box_append(GTK_BOX(head),list_button);
	gtk_box_append(GTK_BOX(body),head);
	scroll=gtk_scrolled_window_new();
	gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll),GTK_POLICY_NEVER,GTK_POLICY_AUTOMATIC);
	rows=gtk_box_new(GTK_ORIENTATION_VERTICAL,2);
	gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll),rows);
	gtk_widget_set_visible(scroll,FALSE);
	gtk_box_append(GTK_BOX(body),scroll);
	gtk_widget_set_visible(card,FALSE);
	gtk_overlay_add_overlay(root,card);
}
GtkWidget *goal_map_widget(void) {return card;}
int goal_map_layout(gboolean show,int x,int y,int right,int bottom) {
	if(!card) return 0;
	show=show && available && right-x>=140 && bottom-y>=100;
	gtk_widget_set_visible(card,show);
	if(!show) return 0;
	int width=MIN(500,right-x);
	gtk_widget_set_size_request(card,width,-1);
	gtk_widget_set_margin_start(card,x);
	gtk_widget_set_margin_top(card,y);
	int list_height=CLAMP((bottom-y)/4,60,166);
	gtk_scrolled_window_set_min_content_height(GTK_SCROLLED_WINDOW(scroll),list_height);
	int h=0;
	gtk_widget_measure(body,GTK_ORIENTATION_VERTICAL,width,&h,NULL,NULL,NULL);
	return y+h+6;
}
gboolean goal_map_has_focus(void) {
	if(!card || !gtk_widget_get_mapped(card)) return FALSE;
	GtkWidget *f=gtk_root_get_focus(gtk_widget_get_root(card));
	return f && (f==card || gtk_widget_is_ancestor(f,card));
}
gboolean goal_map_focus(void) {
	return card && gtk_widget_get_mapped(card) && gtk_widget_grab_focus(title_button);
}
gboolean goal_map_escape(void) {
	if(!expanded || !goal_map_has_focus()) return FALSE;
	gtk_widget_grab_focus(title_button);
	panelCoordinatorAction("map-collapse","");
	return TRUE;
}
void goal_map_begin(const char *title,const char *status,const char *list,gboolean attention,gboolean open) {
	if(!card) return;
	g_clear_pointer(&restore_action,g_free);
	g_clear_pointer(&restore_value,g_free);
	if(goal_map_has_focus()) {
		GtkWidget *focus=gtk_root_get_focus(gtk_widget_get_root(card));
		if(gtk_widget_is_ancestor(focus,rows)) {
			restore_action=g_strdup(g_object_get_data(G_OBJECT(focus),"goal-action"));
			restore_value=g_strdup(g_object_get_data(G_OBJECT(focus),"goal-value"));
		}
	}
	available=title && *title;
	expanded=open;
	gtk_label_set_text(GTK_LABEL(title_label),title?title:"");
	gtk_label_set_text(GTK_LABEL(status_label),status?status:"");
	gtk_label_set_text(GTK_LABEL(list_label),list?list:"Goals");
	gtk_accessible_update_property(GTK_ACCESSIBLE(title_button),GTK_ACCESSIBLE_PROPERTY_LABEL,title?title:"",
		GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,status?status:"",-1);
	if(attention) gtk_widget_add_css_class(status_label,"goal-attention");
	else gtk_widget_remove_css_class(status_label,"goal-attention");
	gtk_widget_set_visible(scroll,open);
	GtkWidget *child;
	while((child=gtk_widget_get_first_child(rows))) gtk_box_remove(GTK_BOX(rows),child);
}
void goal_map_row(const char *text,const char *action,const char *value) {
	if(!card) return;
	GtkWidget *label=label_new();
	gtk_label_set_text(GTK_LABEL(label),text);
	GtkWidget *button=make_button(action,value,label);
	gtk_accessible_update_property(GTK_ACCESSIBLE(button),GTK_ACCESSIBLE_PROPERTY_LABEL,text,-1);
	gtk_box_append(GTK_BOX(rows),button);
	if(restore_action && g_str_equal(restore_action,action) && g_strcmp0(restore_value,value)==0) {
		gtk_widget_grab_focus(button);
		g_clear_pointer(&restore_action,g_free);
	}
}
void goal_map_finish(void) {
	if(!card) return;
	if(restore_action) gtk_widget_grab_focus(title_button);
	g_clear_pointer(&restore_action,g_free);
	g_clear_pointer(&restore_value,g_free);
	relayout();
}
