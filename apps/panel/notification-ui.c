//go:build linux && cgo && panel

#include "notification-ui.h"
#include "home-panel.h"
#include "analog-glass.h"
#include "analog-button.h"
#include "map-pointer.h"
#include "map-guide.h"
#include "overlay-unfold.h"
#include "systems-board.h"
#include "../../internal/shellpaint/paint.h"

extern void panelMarkNotificationsRead(char *);
extern void panel_redraw_node_bell(void);
extern void panelRefreshNotificationLog(void);
extern int panelClearNotificationLog(char *);
extern void panelMarkNotificationRead(guint);
extern int panelDeleteNotification(guint);
extern void panelActivateNotification(guint);
extern void panelNotificationApproval(guint,gboolean);
extern guint panelPendingApprovalNotice(void);
extern void panelResolveNotificationApproval(guint,gboolean);

static GtkWidget *log_pane,*toast,*dismiss_toast;
static GtkWidget *group_list,*combo,*log_header,*last_group,*last_app,*empty,*mark_all;
static GtkWidget *clear_log,*clear_status,*log_keys,*log_shortcuts,*log_list;
static GtkWidget *reader,*reader_back,*reader_source,*reader_stamp,*reader_title,*reader_body,*reader_scroll,*reader_mark,*reader_delete;
static GtkWidget *active_row;
static GtkWidget *toast_content,*toast_source,*toast_stamp,*toast_title,*toast_body;
typedef struct {
	GtkWidget *box,*stamp,*command,*state,*buttons,*reject,*approve;
	guint id;
	gboolean keys,held;
} NoticeApproval;
static NoticeApproval toast_approval,reader_approval;
static int pending_approvals;
static char *toast_node;
static void (*on_region)(void);
static guint toast_timer,toast_id,toast_press_id;
static gboolean repopulating;
static GtkStringList *filter_names;
static GPtrArray *filter_ids;
static GHashTable *source_counts;
static int unread_total;
static char *locked_source,*locked_label;
static gboolean opening_log;
static GPtrArray *rows;
static guint active_id,restore_id,next_focus_id;
static gboolean restore_row_focus;
static gboolean compact_log,reading;
static unsigned held_actions;
// The header band carries the source, arrival time and the 22 px dismiss
// control, centered in the band 5 px from the right edge.
enum { TOAST_INSET=24, TOAST_WIDTH=336, TOAST_HEIGHT=104, TOAST_BAND=28, TOAST_CLOSE=22,
	TOAST_CLOSE_RIGHT=5, TOAST_CLOSE_TOP=(TOAST_BAND-TOAST_CLOSE)/2, TOAST_TOP_INSET=8, TOAST_DIALOG_GAP=8 };
static int toast_bell,toast_dock_gap;
static GdkRectangle toast_bounds;
static GtkWidget *(*toast_dialog)(void);
static void (*toast_moved)(void);

static struct overlay_unfold log_unfold;
static int log_anchor_x;

#define NOTICE_TYPE_LOG_FRAME (notice_log_frame_get_type())
G_DECLARE_FINAL_TYPE(NoticeLogFrame,notice_log_frame,NOTICE,LOG_FRAME,GtkWidget)
struct _NoticeLogFrame { GtkWidget parent; };
G_DEFINE_TYPE(NoticeLogFrame,notice_log_frame,GTK_TYPE_WIDGET)

static void notice_log_frame_dispose(GObject *object) {
	GtkWidget *child=gtk_widget_get_first_child(GTK_WIDGET(object));
	if(child) gtk_widget_unparent(child);
	G_OBJECT_CLASS(notice_log_frame_parent_class)->dispose(object);
}

static void notice_log_frame_snapshot(GtkWidget *widget,GtkSnapshot *snapshot) {
	GtkWidget *child=gtk_widget_get_first_child(widget);
	if(!child || log_unfold.progress<=0.) return;
	if(log_unfold.progress<1.)
		overlay_unfold_clip(snapshot,widget,log_anchor_x,log_unfold.progress);
	gtk_widget_snapshot_child(widget,child,snapshot);
	if(log_unfold.progress<1.) gtk_snapshot_pop(snapshot);
}

static void notice_log_frame_class_init(NoticeLogFrameClass *klass) {
	G_OBJECT_CLASS(klass)->dispose=notice_log_frame_dispose;
	GtkWidgetClass *widget=GTK_WIDGET_CLASS(klass);
	gtk_widget_class_set_layout_manager_type(widget,GTK_TYPE_BIN_LAYOUT);
	widget->snapshot=notice_log_frame_snapshot;
}

static void notice_log_frame_init(NoticeLogFrame *frame) {(void)frame;}

typedef struct {
	char *title,*body,*stamp;
	gboolean unread;
} NoticeText;

static GtkWidget *label(const char *v,const char *cls) {
	GtkWidget *w=gtk_label_new(v);
	gtk_label_set_xalign(GTK_LABEL(w),0);
	gtk_label_set_ellipsize(GTK_LABEL(w),PANGO_ELLIPSIZE_END);
	if(cls) gtk_widget_add_css_class(w,cls);
	return w;
}
static GtkWidget *toast_line(const char *cls,int lines) {
	GtkWidget *w=label("",cls);
	gtk_label_set_single_line_mode(GTK_LABEL(w),lines==1);
	gtk_label_set_lines(GTK_LABEL(w),lines);
	if(lines>1) {
		gtk_label_set_wrap(GTK_LABEL(w),TRUE);
		gtk_label_set_wrap_mode(GTK_LABEL(w),PANGO_WRAP_WORD_CHAR);
	}
	return w;
}

static void toast_text(GtkWidget *w,const char *value) {
	// Notification senders may include line breaks. The toast is a preview,
	// not a document; the log keeps the original formatting.
	g_autofree char *plain=g_strdup(value);
	g_strdelimit(plain,"\r\n\t\v\f",' ');
	gtk_label_set_text(GTK_LABEL(w),plain);
}

// The band caption is one label, "NODE · APP" in tracked capitals with the
// source in the accent color. It expands into the band's free space: GTK
// measures tracked text slightly narrower than it draws, so a label sized
// to its own measurement would ellipsize text that fits.
static void toast_source_text(const char *source,const char *app) {
	g_autofree char *where=g_utf8_strup(source,-1),*by=g_utf8_strup(app,-1);
	g_autofree char *text=g_strdup_printf("%s · %s",where,by);
	toast_text(toast_source,text);
	PangoAttrList *attrs=pango_attr_list_new();
	pango_attr_list_insert(attrs,pango_attr_letter_spacing_new(3*PANGO_SCALE/2));
	PangoAttribute *lit=pango_attr_foreground_new(((shell.accent>>16)&255)*257,((shell.accent>>8)&255)*257,(shell.accent&255)*257);
	lit->start_index=0;
	lit->end_index=strlen(where);
	pango_attr_list_insert(attrs,lit);
	gtk_label_set_attributes(GTK_LABEL(toast_source),attrs);
	pango_attr_list_unref(attrs);
}

static GtkWidget *overlay_content(GtkWidget **content) {
	GtkWidget *w=gtk_overlay_new();
	gtk_overlay_set_child(GTK_OVERLAY(w),analog_glass_new());
	*content=gtk_box_new(GTK_ORIENTATION_VERTICAL,7);
	gtk_widget_add_css_class(*content,"notification-content");
	gtk_overlay_add_overlay(GTK_OVERLAY(w),*content);
	gtk_overlay_set_measure_overlay(GTK_OVERLAY(w),*content,TRUE);
	gtk_widget_set_visible(w,FALSE);
	return w;
}
static GtkWidget *cross(int pad_x,int pad_y) {
	GtkWidget *b=gtk_button_new_from_icon_name("window-close-symbolic");
	analog_button_style(b,pad_x,pad_y);
	gtk_accessible_update_property(GTK_ACCESSIBLE(b),GTK_ACCESSIBLE_PROPERTY_LABEL,"Dismiss",-1);
	gtk_widget_set_focus_on_click(b,FALSE);
	return b;
}
static void close_log_clicked(GtkButton *b,gpointer unused) {(void)b;(void)unused;notice_log_close();}
static void close_toast_clicked(GtkButton *b,gpointer unused) {(void)b;(void)unused;notice_toast_close();}
static gboolean toast_expire(gpointer unused);
static void approval_clicked(GtkButton *b,gpointer approve) {
	guint id=GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(b),"approval-notice-id"));
	if(id && toast && gtk_widget_is_ancestor(GTK_WIDGET(b),toast) &&
		(pango_layout_is_ellipsized(gtk_label_get_layout(GTK_LABEL(toast_approval.command))) ||
		 pango_layout_is_ellipsized(gtk_label_get_layout(GTK_LABEL(toast_title))) ||
		 pango_layout_is_ellipsized(gtk_label_get_layout(GTK_LABEL(toast_body))))) {
		notice_toast_close();
		panelActivateNotification(id);
		return;
	}
	if(id) panelResolveNotificationApproval(id,GPOINTER_TO_INT(approve));
}

static GtkWidget *approval_action(NoticeApproval *a,const char *text,gboolean approve) {
	GtkWidget *button=gtk_button_new_with_label(text);
	analog_button_style(button,8,4);
	gtk_widget_set_focusable(button,a->keys);
	gtk_widget_set_focus_on_click(button,a->keys);
	if(approve) gtk_widget_add_css_class(button,"notification-approve");
	g_object_set_data(G_OBJECT(button),"approval-notice-id",GUINT_TO_POINTER(a->id));
	g_signal_connect(button,"clicked",G_CALLBACK(approval_clicked),GINT_TO_POINTER(approve));
	gtk_box_append(GTK_BOX(a->buttons),button);
	return button;
}

static void approval_init(NoticeApproval *a,GtkWidget *parent,gboolean keys) {
	a->keys=keys;
	a->box=gtk_box_new(GTK_ORIENTATION_VERTICAL,4);
	gtk_widget_add_css_class(a->box,"notification-approval");
	a->stamp=label("","notification-reader-meta");
	gtk_box_append(GTK_BOX(a->box),a->stamp);
	// The toast band already shows the source and time; keep the request
	// number and the divider for the reader.
	gtk_widget_set_visible(a->stamp,keys);
	if(!keys) gtk_widget_add_css_class(a->box,"notification-toast-approval");
	a->command=toast_line("notification-approval-command",2);
	if(keys) {
		gtk_label_set_lines(GTK_LABEL(a->command),-1);
		gtk_label_set_ellipsize(GTK_LABEL(a->command),PANGO_ELLIPSIZE_NONE);
	}
	gtk_box_append(GTK_BOX(a->box),a->command);
	GtkWidget *divider=gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
	gtk_widget_set_visible(divider,keys);
	gtk_box_append(GTK_BOX(a->box),divider);
	GtkWidget *row=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,5);
	gtk_box_append(GTK_BOX(a->box),row);
	a->state=label("","notification-approval-state");
	gtk_widget_set_hexpand(a->state,TRUE);
	gtk_box_append(GTK_BOX(row),a->state);
	a->buttons=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,3);
	gtk_box_append(GTK_BOX(row),a->buttons);
	gtk_widget_set_visible(a->box,FALSE);
	gtk_box_append(GTK_BOX(parent),a->box);
}

void notice_approval_details(guint id,gboolean in_toast,const char *command,const char *state,const char *stamp,gboolean actionable,gboolean pending) {
	NoticeApproval *a=in_toast?&toast_approval:&reader_approval;
	if(!a->box) return;
	gboolean was_visible=gtk_widget_get_visible(a->box);
	if(a->id!=id) {
		if(a->reject) gtk_box_remove(GTK_BOX(a->buttons),a->reject);
		if(a->approve) gtk_box_remove(GTK_BOX(a->buttons),a->approve);
		a->reject=a->approve=NULL;
		a->id=id;
	}
	if(state) {
		gtk_label_set_text(GTK_LABEL(a->stamp),stamp);
		gtk_widget_set_visible(a->command,*command!=0);
		toast_text(a->command,command);
		gtk_label_set_text(GTK_LABEL(a->state),state);
		if(actionable && !a->approve) {
			a->reject=approval_action(a,"Deny",FALSE);
			a->approve=approval_action(a,"Approve",TRUE);
		}
	}
	gtk_widget_set_visible(a->buttons,actionable || (pending && a->approve));
	gtk_widget_set_sensitive(a->buttons,actionable);
	gtk_widget_set_visible(a->box,state!=NULL);
	if(pending) gtk_widget_add_css_class(a->state,"notification-approval-pending");
	else gtk_widget_remove_css_class(a->state,"notification-approval-pending");
	if(in_toast && a->held && !pending && gtk_widget_get_visible(toast) && !toast_timer)
		toast_timer=g_timeout_add_seconds(5,toast_expire,NULL);
	a->held=pending;
	if(in_toast && was_visible!=(state!=NULL)) gtk_widget_queue_allocate(gtk_widget_get_parent(toast));
}

void notice_refresh_toast_approval(void) {
	if(toast && gtk_widget_get_visible(toast)) panelNotificationApproval(toast_id,TRUE);
}

static void toast_pressed(GtkGestureClick *click,int count,double x,double y,gpointer unused) {
	(void)click;(void)count;(void)unused;
	GtkWidget *target=gtk_widget_pick(toast,x,y,GTK_PICK_DEFAULT);
	gboolean decision=target && toast_approval.buttons && gtk_widget_is_ancestor(target,toast_approval.buttons);
	toast_press_id=decision?0:toast_id;
}
static void toast_stopped(GtkGestureClick *click,gpointer unused) {
	(void)click;(void)unused;
	toast_press_id=0;
}
static void toast_released(GtkGestureClick *click,int count,double x,double y,gpointer unused) {
	(void)click;(void)count;(void)unused;
	guint id=toast_press_id;
	toast_press_id=0;
	if(!id || id!=toast_id || !gtk_widget_contains(toast,x,y)) return;
	notice_toast_close();
	panelActivateNotification(id);
}
static const char *selected_scope(void) {
	if(locked_source) return locked_source;
	guint index=gtk_drop_down_get_selected(GTK_DROP_DOWN(combo));
	if(index>=filter_ids->len) return NULL;
	return index?g_ptr_array_index(filter_ids,index):"";
}
static void mark_read(GtkButton *b,gpointer unused) {
	(void)b;(void)unused;
	g_autofree char *source=g_strdup(selected_scope());
	if(source) panelMarkNotificationsRead(source);
}
static void log_guide(GtkDrawingArea *area,cairo_t *cr,int width,int height,gpointer data) {
	(void)area;(void)height;(void)data;notification_log_guide_draw(cr,width);
}

static void log_close_guide(GtkDrawingArea *area,cairo_t *cr,int width,int height,gpointer data) {
	(void)area;(void)height;(void)data;notification_log_close_guide_draw(cr,width);
}

static void hide_log_error(void) {
	gtk_widget_set_visible(clear_status,FALSE);
}

static void clear_selected(GtkButton *b,gpointer unused) {
	(void)b;(void)unused;
	g_autofree char *source=g_strdup(selected_scope());
	if(!source || !gtk_widget_get_sensitive(clear_log))return;
	hide_log_error();
	if(!panelClearNotificationLog(source)) {
		gtk_label_set_text(GTK_LABEL(clear_status),"Could not clear notifications. History was kept.");
		gtk_widget_set_visible(clear_status,TRUE);
	}
}

static guint row_id(GtkWidget *row) {
	return row?GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(row),"notice-id")):0;
}

static GtkWidget *focused_row(void) {
	GtkRoot *root=gtk_widget_get_root(log_pane);
	GtkWidget *focus=root?gtk_root_get_focus(root):NULL;
	return row_id(focus)?focus:NULL;
}

static GtkWidget *row_group(GtkWidget *row) {
	return g_object_get_data(G_OBJECT(row),"notice-group");
}

static GtkWidget *visible_row(guint id) {
	for(guint i=0;i<rows->len;i++) {
		GtkWidget *row=g_ptr_array_index(rows,i);
		if((!id || row_id(row)==id) && gtk_widget_get_visible(row_group(row))) return row;
	}
	return NULL;
}

static GtkWidget *neighbor_row(GtkWidget *row,int step) {
	guint i;
	if(!g_ptr_array_find(rows,row,&i)) return NULL;
	for(int n=(int)i+step;n>=0 && n<(int)rows->len;n+=step) {
		GtkWidget *candidate=g_ptr_array_index(rows,n);
		if(gtk_widget_get_visible(row_group(candidate))) return candidate;
	}
	return NULL;
}

static void focus_row(GtkWidget *row) {gtk_widget_grab_focus(row?row:log_pane);}

static void reader_layout(void) {
	gtk_widget_set_visible(log_list,!compact_log || !reading);
	gtk_widget_set_visible(reader,!compact_log || reading);
	gtk_widget_set_visible(reader_back,compact_log);
}

static void select_app(GtkWidget *row,gboolean selected) {
	if(!row) return;
	GtkWidget *app=gtk_widget_get_parent(row);
	if(selected) gtk_widget_add_css_class(app,"notification-app-selected");
	else gtk_widget_remove_css_class(app,"notification-app-selected");
	gtk_widget_queue_draw(g_object_get_data(G_OBJECT(row_group(row)),"notice-route"));
}

static void select_notice(GtkWidget *row) {
	GtkWidget *previous_app=active_row?gtk_widget_get_parent(active_row):NULL;
	GtkWidget *app=row?gtk_widget_get_parent(row):NULL;
	if(previous_app!=app) {
		select_app(active_row,FALSE);
		select_app(row,TRUE);
	}
	if(active_row && active_row!=row) {
		analog_item_select(active_row,FALSE);
		gtk_accessible_update_state(GTK_ACCESSIBLE(active_row),GTK_ACCESSIBLE_STATE_SELECTED,FALSE,-1);
	}
	active_row=row;
	const NoticeText *text=row?g_object_get_data(G_OBJECT(row),"notice-text"):NULL;
	if(row) {
		analog_item_select(row,TRUE);
		gtk_accessible_update_state(GTK_ACCESSIBLE(row),GTK_ACCESSIBLE_STATE_SELECTED,TRUE,-1);
	}
	const char *scope=row?g_object_get_data(G_OBJECT(row_group(row)),"source-label"):NULL;
	const char *name=app?gtk_label_get_text(GTK_LABEL(gtk_widget_get_first_child(app))):NULL;
	g_autofree char *source=text?g_strdup_printf("%s · %s",scope,name):NULL;
	gtk_label_set_text(GTK_LABEL(reader_source),source?source:"");
	gtk_label_set_text(GTK_LABEL(reader_stamp),text?text->stamp:"");
	gtk_label_set_text(GTK_LABEL(reader_title),text?text->title:"");
	if(g_strcmp0(gtk_label_get_text(GTK_LABEL(reader_body)),text?text->body:"")!=0)
		gtk_label_set_text(GTK_LABEL(reader_body),text?text->body:"");
	if(active_id!=row_id(row))
		gtk_adjustment_set_value(gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(reader_scroll)),0);
	active_id=row_id(row);
	panelNotificationApproval(active_id,FALSE);
	gtk_widget_set_sensitive(reader_mark,text && text->unread);
	gtk_widget_set_sensitive(reader_delete,text!=NULL);
	if(!row && reading) {
		reading=FALSE;
		reader_layout();
	}
}

static void read_notice(GtkWidget *row) {
	select_notice(row);
	if(compact_log) {
		reading=TRUE;
		reader_layout();
		gtk_widget_grab_focus(reader_back);
	} else gtk_widget_grab_focus(reader_body);
}

static void reader_back_clicked(GtkButton *button,gpointer unused) {
	(void)button;(void)unused;
	reading=FALSE;
	reader_layout();
	focus_row(active_row);
}

static void delete_notice(GtkWidget *row) {
	if(!row) return;
	GtkWidget *next=neighbor_row(row,1);
	if(!next) next=neighbor_row(row,-1);
	next_focus_id=row_id(next);
	hide_log_error();
	if(!panelDeleteNotification(row_id(row))) {
		gtk_label_set_text(GTK_LABEL(clear_status),"Could not delete the notification. History was kept.");
		gtk_widget_set_visible(clear_status,TRUE);
	}
	next_focus_id=0;
}

static void reader_mark_clicked(GtkButton *button,gpointer unused) {
	(void)button;(void)unused;
	if(!active_id) return;
	panelMarkNotificationRead(active_id);
	if(reading) gtk_widget_grab_focus(reader_back);
	else focus_row(active_row);
}

static void reader_delete_clicked(GtkButton *button,gpointer unused) {
	(void)button;(void)unused;
	delete_notice(active_row);
	if(reading || active_row) gtk_widget_grab_focus(reading?reader_back:active_row);
	else focus_row(NULL);
}

static void row_focus_changed(GtkWidget *row,GParamSpec *prop,gpointer unused) {
	(void)prop;(void)unused;
	if(gtk_widget_has_focus(row) && active_row!=row) select_notice(row);
}

static void row_clicked(GtkGestureClick *click,int count,double x,double y,gpointer unused) {
	(void)count;(void)x;(void)y;(void)unused;
	GtkWidget *row=gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(click));
	if(compact_log) read_notice(row);
	else focus_row(row);
}

static unsigned action_key(guint key) {
	switch(key) {
	case GDK_KEY_BackSpace: return 1;
	case GDK_KEY_space: return 2;
	case GDK_KEY_Return: case GDK_KEY_KP_Enter: return 4;
	default: return 0;
	}
}

static gboolean row_key(GtkEventControllerKey *keys,guint key,guint code,GdkModifierType mods,gpointer unused) {
	(void)keys;(void)code;(void)unused;
	const GdkModifierType commands=GDK_CONTROL_MASK|GDK_ALT_MASK|GDK_SUPER_MASK|GDK_META_MASK|GDK_HYPER_MASK;
	unsigned action=action_key(key);
	if(action & held_actions) return TRUE;
	if(mods & commands) return FALSE;
	if(mods & GDK_SHIFT_MASK) {
		if(key!=GDK_KEY_BackSpace && key!=GDK_KEY_Return && key!=GDK_KEY_KP_Enter) return FALSE;
		GtkWidget *button=gtk_widget_get_first_child(combo);
		if(GTK_IS_TOGGLE_BUTTON(button) && gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(button))) return FALSE;
		held_actions|=action;
		hide_log_error();
		if(key==GDK_KEY_BackSpace) {
			if(!focused_row()) focus_row(NULL);
			clear_selected(NULL,NULL);
		} else mark_read(NULL,NULL);
		return TRUE;
	}
	GtkWidget *row=focused_row();
	if(!row) return FALSE;
	int step=0;
	switch(gdk_keyval_to_lower(key)) {
	case GDK_KEY_w: case GDK_KEY_a: case GDK_KEY_Up: case GDK_KEY_Left: step=-1;break;
	case GDK_KEY_s: case GDK_KEY_d: case GDK_KEY_Down: case GDK_KEY_Right: step=1;break;
	}
	if(step) {
		GtkWidget *next=neighbor_row(row,step);
		if(next) focus_row(next);
		return TRUE;
	}
	if(!action) return FALSE;
	held_actions|=action;
	if(key==GDK_KEY_BackSpace) delete_notice(row);
	else if(key==GDK_KEY_space) read_notice(row);
	else panelMarkNotificationRead(row_id(row));
	return TRUE;
}

static void row_key_released(GtkEventControllerKey *keys,guint key,guint code,GdkModifierType mods,gpointer unused) {
	(void)keys;(void)code;(void)mods;(void)unused;
	held_actions&=~action_key(key);
}

static void log_focus_left(GtkEventControllerFocus *focus,gpointer unused) {
	(void)focus;(void)unused;
	held_actions=0;
}

static void filter(GtkDropDown *b,GParamSpec *prop,gpointer unused) {
	(void)prop;(void)unused;
	if(repopulating) return;
	if(prop) hide_log_error();
	(void)b;
	const char *scope=selected_scope();
	const char *key=scope && *scope?scope:NULL;
	gboolean records=FALSE;
	for (GtkWidget *g=gtk_widget_get_first_child(group_list);g;g=gtk_widget_get_next_sibling(g)) {
		const char *id=g_object_get_data(G_OBJECT(g),"source");
		gboolean show=!key || g_strcmp0(key,id)==0;
		gtk_widget_set_visible(g,show);
		records|=show;
	}
	gtk_widget_set_sensitive(clear_log,records);
	gtk_widget_set_sensitive(mark_all,key?notice_source_unread(key)>0:unread_total>0);
	gtk_label_set_text(GTK_LABEL(empty),key?"No notifications for this Node.":"No notifications yet.");
	gtk_widget_set_visible(empty,!records);
	if(prop && notice_log_visible()) {
		reading=FALSE;
		reader_layout();
		select_notice(visible_row(0));
		focus_row(active_row);
	}
}

static GtkWidget *log_scroll_new(GtkWidget *content,gboolean follow_focus) {
	GtkWidget *scroll=gtk_scrolled_window_new();
	gtk_widget_add_css_class(scroll,"notification-log-scroll");
	gtk_scrolled_window_set_overlay_scrolling(GTK_SCROLLED_WINDOW(scroll),FALSE);
	gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll),GTK_POLICY_NEVER,GTK_POLICY_AUTOMATIC);
	gtk_widget_set_vexpand(scroll,TRUE);
	GtkWidget *viewport=gtk_viewport_new(NULL,NULL);
	gtk_viewport_set_scroll_to_focus(GTK_VIEWPORT(viewport),follow_focus);
	gtk_viewport_set_child(GTK_VIEWPORT(viewport),content);
	gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll),viewport);
	return scroll;
}

static GtkWidget *reader_new(void) {
	GtkWidget *box=gtk_box_new(GTK_ORIENTATION_VERTICAL,7);
	gtk_widget_set_hexpand(box,TRUE);
	gtk_widget_add_css_class(box,"notification-reader");
	reader_back=gtk_button_new_with_label("‹  Back to list");
	analog_button_style(reader_back,8,4);
	gtk_widget_set_halign(reader_back,GTK_ALIGN_START);
	g_signal_connect(reader_back,"clicked",G_CALLBACK(reader_back_clicked),NULL);
	gtk_box_append(GTK_BOX(box),reader_back);
	GtkWidget *meta=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,6);
	reader_source=label("","notification-reader-meta");
	gtk_widget_set_hexpand(reader_source,TRUE);
	gtk_box_append(GTK_BOX(meta),reader_source);
	reader_stamp=label("","notification-reader-meta");
	gtk_box_append(GTK_BOX(meta),reader_stamp);
	gtk_box_append(GTK_BOX(box),meta);
	reader_title=label("","notification-reader-title");
	gtk_label_set_ellipsize(GTK_LABEL(reader_title),PANGO_ELLIPSIZE_NONE);
	gtk_label_set_wrap(GTK_LABEL(reader_title),TRUE);
	gtk_label_set_wrap_mode(GTK_LABEL(reader_title),PANGO_WRAP_WORD_CHAR);
	gtk_label_set_max_width_chars(GTK_LABEL(reader_title),32);
	gtk_box_append(GTK_BOX(box),reader_title);

	reader_body=label("",NULL);
	gtk_widget_set_valign(reader_body,GTK_ALIGN_START);
	gtk_label_set_ellipsize(GTK_LABEL(reader_body),PANGO_ELLIPSIZE_NONE);
	gtk_label_set_wrap(GTK_LABEL(reader_body),TRUE);
	gtk_label_set_wrap_mode(GTK_LABEL(reader_body),PANGO_WRAP_WORD_CHAR);
	gtk_label_set_max_width_chars(GTK_LABEL(reader_body),36);
	gtk_label_set_selectable(GTK_LABEL(reader_body),TRUE);
	reader_scroll=log_scroll_new(reader_body,FALSE);
	gtk_box_append(GTK_BOX(box),reader_scroll);
	approval_init(&reader_approval,box,TRUE);

	GtkWidget *actions=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,4);
	gtk_widget_set_halign(actions,GTK_ALIGN_END);
	reader_mark=gtk_button_new_with_label("Mark read");
	analog_button_style(reader_mark,8,4);
	g_signal_connect(reader_mark,"clicked",G_CALLBACK(reader_mark_clicked),NULL);
	gtk_box_append(GTK_BOX(actions),reader_mark);
	reader_delete=gtk_button_new_with_label("Delete");
	analog_button_style(reader_delete,8,4);
	g_signal_connect(reader_delete,"clicked",G_CALLBACK(reader_delete_clicked),NULL);
	gtk_box_append(GTK_BOX(actions),reader_delete);
	gtk_box_append(GTK_BOX(box),actions);
	return box;
}

static void shortcuts_toggled(GtkToggleButton *button,gpointer unused) {
	(void)unused;
	gboolean shown=gtk_toggle_button_get_active(button);
	gtk_widget_set_visible(log_keys,shown);
	analog_button_label(GTK_WIDGET(button),shown?"⌄  Keyboard shortcuts":"›  Keyboard shortcuts");
	gtk_accessible_update_state(GTK_ACCESSIBLE(button),GTK_ACCESSIBLE_STATE_EXPANDED,shown,-1);
}

static void filter_label_setup(GtkSignalListItemFactory *factory,GtkListItem *item,gpointer unused) {
	(void)factory;(void)unused;
	GtkWidget *caption=label("",NULL);
	gtk_label_set_max_width_chars(GTK_LABEL(caption),22);
	gtk_list_item_set_child(item,caption);
}

static void filter_label_bind(GtkSignalListItemFactory *factory,GtkListItem *item,gpointer unused) {
	(void)factory;(void)unused;
	GtkStringObject *name=GTK_STRING_OBJECT(gtk_list_item_get_item(item));
	gtk_label_set_text(GTK_LABEL(gtk_list_item_get_child(item)),gtk_string_object_get_string(name));
}

void notice_init(GtkOverlay *root,void (*region)(void)) {
	on_region=region;


	GtkWidget *body;
	GtkWidget *stack=overlay_content(&body);
	log_pane=g_object_new(NOTICE_TYPE_LOG_FRAME,NULL);
	gtk_widget_set_visible(log_pane,FALSE);
	gtk_widget_set_parent(stack,log_pane);
	gtk_widget_set_visible(stack,TRUE);
	gtk_widget_set_focusable(log_pane,TRUE);
	rows=g_ptr_array_new();
	GtkEventController *keys=gtk_event_controller_key_new();
	gtk_event_controller_set_propagation_phase(keys,GTK_PHASE_CAPTURE);
	g_signal_connect(keys,"key-pressed",G_CALLBACK(row_key),NULL);
	g_signal_connect(keys,"key-released",G_CALLBACK(row_key_released),NULL);
	gtk_widget_add_controller(log_pane,keys);
	GtkEventController *focus=gtk_event_controller_focus_new();
	g_signal_connect(focus,"leave",G_CALLBACK(log_focus_left),NULL);
	gtk_widget_add_controller(log_pane,focus);
	analog_glass_set_scene_backdrop(gtk_overlay_get_child(GTK_OVERLAY(stack)),SCENE_GLASS_LOG);
	gtk_widget_add_css_class(body,"notification-log-content");
	gtk_box_set_spacing(GTK_BOX(body),7);
	gtk_widget_set_halign(log_pane,GTK_ALIGN_START);gtk_widget_set_valign(log_pane,GTK_ALIGN_END);
	gtk_overlay_add_overlay(root,log_pane);
	GtkWidget *header=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,4);
	gtk_box_append(GTK_BOX(body),header);
	log_header=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,6);
	gtk_widget_set_hexpand(log_header,TRUE);
	gtk_box_append(GTK_BOX(header),log_header);
	GtkWidget *heading=label("Notices","notification-title");
	gtk_widget_add_css_class(heading,"shell-system-title");
	gtk_widget_set_hexpand(heading,TRUE);
	gtk_box_append(GTK_BOX(log_header),heading);
	GtkWidget *row=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,4);
	gtk_box_append(GTK_BOX(log_header),row);
	filter_names=gtk_string_list_new(NULL);
	filter_ids=g_ptr_array_new_with_free_func(g_free);
	combo=gtk_drop_down_new(G_LIST_MODEL(g_object_ref(filter_names)),NULL);
	gtk_widget_add_css_class(combo,"notification-filter");
	GtkListItemFactory *factory=gtk_signal_list_item_factory_new();
	g_signal_connect(factory,"setup",G_CALLBACK(filter_label_setup),NULL);
	g_signal_connect(factory,"bind",G_CALLBACK(filter_label_bind),NULL);
	gtk_drop_down_set_factory(GTK_DROP_DOWN(combo),factory);
	g_object_unref(factory);
	GtkWidget *filter_button=gtk_widget_get_first_child(combo);
	if(GTK_IS_TOGGLE_BUTTON(filter_button)) analog_button_style(filter_button,8,5);
	gtk_widget_set_hexpand(combo,TRUE);
	gtk_accessible_update_property(GTK_ACCESSIBLE(combo),GTK_ACCESSIBLE_PROPERTY_LABEL,"Filter by Node",-1);
	g_signal_connect(combo,"notify::selected",G_CALLBACK(filter),NULL);
	gtk_box_append(GTK_BOX(row),combo);
	mark_all=gtk_button_new_with_label("Mark all read");
	analog_button_style(mark_all,10,6);
	g_signal_connect(mark_all,"clicked",G_CALLBACK(mark_read),NULL);
	gtk_box_append(GTK_BOX(row),mark_all);
	clear_log=gtk_button_new_with_label("Clear");
	analog_button_style(clear_log,10,6);
	g_signal_connect(clear_log,"clicked",G_CALLBACK(clear_selected),NULL);
	gtk_box_append(GTK_BOX(row),clear_log);
	GtkWidget *b=cross(8,5);
	gtk_widget_set_valign(b,GTK_ALIGN_START);
	g_signal_connect(b,"clicked",G_CALLBACK(close_log_clicked),NULL);
	gtk_box_append(GTK_BOX(header),b);
	gtk_box_append(GTK_BOX(body),gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
	clear_status=label("","notification-meta");
	gtk_box_append(GTK_BOX(body),clear_status);
	hide_log_error();
	GtkWidget *panes=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8);
	gtk_widget_set_vexpand(panes,TRUE);
	gtk_box_append(GTK_BOX(body),panes);
	GtkWidget *list=gtk_box_new(GTK_ORIENTATION_VERTICAL,4);
	group_list=gtk_box_new(GTK_ORIENTATION_VERTICAL,8);
	gtk_box_append(GTK_BOX(list),group_list);
	empty=label("No notifications yet.","notification-empty");gtk_box_append(GTK_BOX(list),empty);
	log_list=log_scroll_new(list,TRUE);
	gtk_box_append(GTK_BOX(panes),log_list);
	reader=reader_new();
	gtk_box_append(GTK_BOX(panes),reader);
	reader_layout();

	gtk_box_append(GTK_BOX(body),gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
	GtkWidget *footer=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,6);
	gtk_box_append(GTK_BOX(body),footer);
	log_shortcuts=gtk_toggle_button_new_with_label("›  Keyboard shortcuts");
	analog_button_style(log_shortcuts,6,3);
	gtk_accessible_update_property(GTK_ACCESSIBLE(log_shortcuts),GTK_ACCESSIBLE_PROPERTY_LABEL,"Keyboard shortcuts",-1);
	gtk_accessible_update_state(GTK_ACCESSIBLE(log_shortcuts),GTK_ACCESSIBLE_STATE_EXPANDED,FALSE,-1);
	g_signal_connect(log_shortcuts,"toggled",G_CALLBACK(shortcuts_toggled),NULL);
	gtk_box_append(GTK_BOX(footer),log_shortcuts);
	GtkWidget *closers=gtk_drawing_area_new();
	gtk_widget_set_hexpand(closers,TRUE);
	gtk_widget_set_can_target(closers,FALSE);
	gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(closers),80);
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(closers),log_close_guide,NULL,NULL);
	gtk_box_append(GTK_BOX(footer),closers);
	log_keys=gtk_drawing_area_new();
	gtk_widget_set_can_target(log_keys,FALSE);
	gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(log_keys),40);
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(log_keys),log_guide,NULL,NULL);
	gtk_box_append(GTK_BOX(body),log_keys);
	gtk_widget_set_visible(log_keys,FALSE);
	gtk_accessible_update_property(GTK_ACCESSIBLE(log_pane),GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,
		"W or A moves to the previous record. S or D moves to the next record. "
		"Backspace deletes the focused record. Space opens it for reading. "
		"Enter marks it as read. Shift plus Enter marks all in this view as read. "
		"Shift plus Backspace deletes all in this view. Q, N or Escape closes the notification log.",-1);
	notice_log_begin();notice_log_end();
}

static gboolean position_toast(GtkOverlay *root,GtkWidget *child,GdkRectangle *allocation,gpointer data) {
	(void)data;
	if(child==dismiss_toast) {
		GtkRequisition size;
		gtk_widget_get_preferred_size(child,NULL,&size);
		*allocation=(GdkRectangle){
			toast_bounds.x+MAX(0,toast_bounds.width-TOAST_CLOSE_RIGHT-size.width),
			toast_bounds.y+TOAST_CLOSE_TOP,size.width,size.height};
		return TRUE;
	}
	if(child!=toast) return FALSE;

	// The root allocates the dock and dialogs before these two overlays.
	// Read the dialog bounds here so the toast follows the same layout pass.
	int w=gtk_widget_get_width(GTK_WIDGET(root));
	int h=gtk_widget_get_height(GTK_WIDGET(root));
	int inset=MIN(TOAST_INSET,MAX(0,(w-1)/2));
	int width=MIN(TOAST_WIDTH,MAX(1,w-2*inset));
	int height=TOAST_HEIGHT;
	if(gtk_widget_get_visible(toast_approval.box)) {
		int natural;
		gtk_widget_measure(toast_content,GTK_ORIENTATION_VERTICAL,width,NULL,&natural,NULL,NULL);
		height=MAX(height,natural);
	}
	int max_left=MAX(inset,w-inset-width);
	int left=CLAMP(toast_bell-width/2,inset,max_left);
	int top=MAX(0,h-toast_dock_gap-height);
	graphene_rect_t dock_bounds=GRAPHENE_RECT_INIT(left-TOAST_DIALOG_GAP,top-TOAST_DIALOG_GAP,
		width+2*TOAST_DIALOG_GAP,height+2*TOAST_DIALOG_GAP);
	graphene_rect_t dialog_bounds,overlap;
	GtkWidget *dialog=toast_dialog();
	if(dialog && gtk_widget_get_mapped(dialog) &&
		gtk_widget_compute_bounds(dialog,GTK_WIDGET(root),&dialog_bounds) &&
		graphene_rect_intersection(&dock_bounds,&dialog_bounds,&overlap)) {
		int dialog_top=(int)floorf(dialog_bounds.origin.y);
		int above=dialog_top-TOAST_DIALOG_GAP-height;
		if(above>=TOAST_TOP_INSET) {
			int center=(int)(dialog_bounds.origin.x+dialog_bounds.size.width/2);
			left=CLAMP(center-width/2,inset,max_left);
			top=above;
		} else {
			int before=(int)floorf(dialog_bounds.origin.x)-TOAST_DIALOG_GAP-width;
			int after=(int)ceilf(dialog_bounds.origin.x+dialog_bounds.size.width)+TOAST_DIALOG_GAP;
			// Keep the toast eligible for layout until it expires, even when
			// the current viewport has no room to paint it with clearance.
			if(before>=inset && (after>max_left || left-before<=after-left)) left=before;
			else if(after<=max_left) left=after;
			else left=w;
			top=CLAMP(dialog_top,0,top);
		}
	}
	*allocation=(GdkRectangle){left,top,width,height};
	if(!gdk_rectangle_equal(&toast_bounds,allocation)) {
		toast_bounds=*allocation;
		toast_moved();
	}
	return TRUE;
}

void notice_toast_init(GtkOverlay *root,GtkWidget *(*dialog)(void),void (*moved)(void)) {
	toast_dialog=dialog;
	toast_moved=moved;
	GtkWidget *body;
	toast=overlay_content(&body);
	gtk_widget_add_css_class(toast,"notification-toast");
	gtk_overlay_set_measure_overlay(GTK_OVERLAY(toast),body,FALSE);
	gtk_widget_set_overflow(toast,GTK_OVERFLOW_HIDDEN);
	gtk_widget_set_cursor_from_name(toast,"pointer");
	GtkGesture *click=gtk_gesture_click_new();
	gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(click),GDK_BUTTON_PRIMARY);
	g_signal_connect(click,"pressed",G_CALLBACK(toast_pressed),NULL);
	g_signal_connect(click,"stopped",G_CALLBACK(toast_stopped),NULL);
	g_signal_connect(click,"released",G_CALLBACK(toast_released),NULL);
	gtk_widget_add_controller(toast,GTK_EVENT_CONTROLLER(click));
	gtk_overlay_add_overlay(root,toast);
	gtk_overlay_set_clip_overlay(root,toast,TRUE);
	toast_content=body;
	gtk_widget_remove_css_class(body,"notification-content");
	gtk_widget_add_css_class(body,"notification-toast-content");
	gtk_box_set_spacing(GTK_BOX(body),0);
	analog_glass_set_band(gtk_overlay_get_child(GTK_OVERLAY(toast)),TOAST_BAND);
	// Header band: source glyph, Node or Home, app, arrival time. Dismiss is a
	// separate overlay seated at the band's right end.
	GtkWidget *band=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,6);
	gtk_widget_add_css_class(band,"notification-toast-band");
	gtk_widget_set_size_request(band,-1,TOAST_BAND);
	gtk_widget_set_margin_end(band,TOAST_CLOSE_RIGHT+TOAST_CLOSE+7);
	gtk_widget_set_can_target(band,FALSE);
	gtk_box_append(GTK_BOX(body),band);
	GtkWidget *icon=gtk_image_new_from_icon_name("preferences-system-notifications-symbolic");
	gtk_image_set_pixel_size(GTK_IMAGE(icon),12);
	gtk_widget_add_css_class(icon,"notification-toast-glyph");
	gtk_widget_set_valign(icon,GTK_ALIGN_CENTER);
	gtk_box_append(GTK_BOX(band),icon);
	toast_source=toast_line("notification-toast-source",1);
	gtk_widget_set_hexpand(toast_source,TRUE);
	gtk_box_append(GTK_BOX(band),toast_source);
	toast_stamp=label("","notification-toast-stamp");
	gtk_label_set_ellipsize(GTK_LABEL(toast_stamp),PANGO_ELLIPSIZE_NONE);
	gtk_box_append(GTK_BOX(band),toast_stamp);
	GtkWidget *copy=gtk_box_new(GTK_ORIENTATION_VERTICAL,1);
	gtk_widget_add_css_class(copy,"notification-toast-main");
	gtk_box_append(GTK_BOX(body),copy);
	toast_title=toast_line("notification-title",1);gtk_widget_set_can_target(toast_title,FALSE);
	gtk_box_append(GTK_BOX(copy),toast_title);
	toast_body=toast_line("notification-toast-body",2);gtk_widget_set_can_target(toast_body,FALSE);
	gtk_box_append(GTK_BOX(copy),toast_body);
	approval_init(&toast_approval,copy,FALSE);
	dismiss_toast=cross((TOAST_CLOSE-16)/2,(TOAST_CLOSE-16)/2);
	gtk_widget_add_css_class(dismiss_toast,"notification-toast-dismiss");
	gtk_widget_set_focusable(dismiss_toast,FALSE);
	g_signal_connect(dismiss_toast,"clicked",G_CALLBACK(close_toast_clicked),NULL);
	// Keep dismiss above the toast so its click never activates the body.
	gtk_overlay_add_overlay(root,dismiss_toast);
	gtk_overlay_set_clip_overlay(root,dismiss_toast,TRUE);
	gtk_widget_set_visible(dismiss_toast,FALSE);
	g_signal_connect(root,"get-child-position",G_CALLBACK(position_toast),NULL);
}
GtkWidget *notice_log_widget(void) { return log_pane; }
// The pane can still be drawing its fold after releasing input.
static gboolean log_open;
static guint log_tick;
int notice_log_visible(void) { return log_pane && log_open; }

static gboolean log_animations(void) {
	gboolean enabled=TRUE;
	g_object_get(gtk_widget_get_settings(log_pane),"gtk-enable-animations",&enabled,NULL);
	return enabled;
}
static gboolean log_unfold_frame(GtkWidget *widget,GdkFrameClock *clock,gpointer data) {
	(void)data;
	overlay_unfold_advance(&log_unfold,gdk_frame_clock_get_frame_time(clock),log_animations());
	gtk_widget_queue_draw(widget);
	if(log_unfold.progress!=log_unfold.target) return G_SOURCE_CONTINUE;
	log_tick=0;
	if(!log_open) gtk_widget_set_visible(widget,FALSE);
	return G_SOURCE_REMOVE;
}

static void animate_log(gboolean instant) {
	if(log_unfold.target!=log_open) overlay_unfold_start(&log_unfold,log_open);
	if(!instant && log_animations() && log_unfold.progress!=log_unfold.target &&
		(log_open || gtk_widget_get_mapped(log_pane))) {
		if(!log_tick) log_tick=gtk_widget_add_tick_callback(log_pane,log_unfold_frame,NULL,NULL);
	} else {
		if(log_tick) gtk_widget_remove_tick_callback(log_pane,log_tick);
		log_tick=0;
		log_unfold.progress=log_unfold.target;
		if(!log_open) gtk_widget_set_visible(log_pane,FALSE);
	}
	gtk_widget_queue_draw(log_pane);
}
void notice_unread_count(int count) { home_dock_notice_count(count); }
void notice_pending_approvals(int count) {
	if(pending_approvals==count) return;
	pending_approvals=count;
	panel_redraw_node_bell();
}
int notice_pending_approval_count(void) {return pending_approvals;}
static gboolean toast_on_screen(void) {
	return toast && gtk_widget_get_visible(toast) &&
		toast_bounds.x<gtk_widget_get_width(gtk_widget_get_parent(toast));
}
GtkWidget *notice_toast_target(void) {
	return toast_id && toast_on_screen()?toast:NULL;
}
GtkWidget *notice_close_target(void) {
	return toast_on_screen()?dismiss_toast:NULL;
}
void notice_layout(int w,int h,int bell,int gap,int top_clearance) {
	if(!log_pane) return;
	int width=MIN(728,MAX(1,w-48));
	gboolean compact=width<560;
	if(compact_log!=compact) {
		GtkRoot *root=gtk_widget_get_root(log_pane);
		GtkWidget *focus=root?gtk_root_get_focus(root):NULL;
		reading=compact && focus && gtk_widget_is_ancestor(focus,reader);
		compact_log=compact;
		if(compact) gtk_widget_add_css_class(reader,"notification-compact-reader");
		else gtk_widget_remove_css_class(reader,"notification-compact-reader");
		reader_layout();
		if(reading) gtk_widget_grab_focus(reader_back);
		else if(focus==reader_back) focus_row(active_row);
	}
	gtk_orientable_set_orientation(GTK_ORIENTABLE(log_header),width<620?GTK_ORIENTATION_VERTICAL:GTK_ORIENTATION_HORIZONTAL);
	gtk_widget_set_hexpand(log_list,compact);
	gtk_widget_set_size_request(log_list,compact?-1:(width-40)*42/100,-1);
	gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(log_keys),width-28<272?60:40);
	gtk_widget_set_size_request(log_pane,width,CLAMP(h-gap-top_clearance,100,536));
	int left=CLAMP(bell-width/2,24,MAX(24,w-24-width));
	log_anchor_x=bell-left;
	gtk_widget_set_margin_start(log_pane,left);
	gtk_widget_set_margin_bottom(log_pane,gap);
	if(bell!=toast_bell || gap!=toast_dock_gap) {
		toast_bell=bell;
		toast_dock_gap=gap;
		if(toast && gtk_widget_get_visible(toast)) gtk_widget_queue_allocate(gtk_widget_get_parent(toast));
	}
}
static void notice_log_open_for(const char *source,const char *name,guint id) {
	const gboolean scoped=source && *source;
	g_free(locked_source);
	g_free(locked_label);
	locked_source=scoped?g_strdup(source):NULL;
	locked_label=scoped?g_strdup(name):NULL;
	gtk_widget_set_visible(combo,!scoped);
	reading=FALSE;
	reader_layout();
	log_open=TRUE;
	gtk_widget_set_sensitive(log_pane,TRUE);
	gtk_widget_set_visible(log_pane,TRUE);
	opening_log=TRUE;
	next_focus_id=id;
	panelRefreshNotificationLog();
	if(id && active_id==id && compact_log) read_notice(active_row);
	next_focus_id=0;
	opening_log=FALSE;
	home_dock_notice_open(TRUE);on_region();
	animate_log(FALSE);
}
void notice_log_toggle_for(const char *source,const char *name) {
	if(notice_log_close()) return;
	guint pending=panelPendingApprovalNotice();
	notice_log_open_for(pending?NULL:source,pending?NULL:name,pending);
}
void notice_log_open_entry(const char *source,const char *name,guint id) {
	notice_log_open_for(source,name,id);
}
void notice_log_toggle(void) {notice_log_toggle_for(NULL,NULL);}
int notice_source_unread(const char *source) {
	return source_counts && source?GPOINTER_TO_INT(g_hash_table_lookup(source_counts,source)):0;
}
void notice_set_source_count(const char *source,int count) {
	if(!source_counts)source_counts=g_hash_table_new_full(g_str_hash,g_str_equal,g_free,NULL);
	if(count) g_hash_table_replace(source_counts,g_strdup(source),GINT_TO_POINTER(count));
	else g_hash_table_remove(source_counts,source);
	if(notice_log_visible())filter(GTK_DROP_DOWN(combo),NULL,NULL);
	panel_redraw_node_bell();
}
gboolean notice_log_dismiss(gboolean instant) {
	if(!log_pane) return FALSE;
	if(!log_open) {
		if(instant && log_tick) animate_log(TRUE);
		return FALSE;
	}
	log_open=FALSE;
	hide_log_error();
	gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(log_shortcuts),FALSE);
	g_clear_pointer(&locked_source,g_free);
	g_clear_pointer(&locked_label,g_free);
	held_actions=0;
	// The exit is paint only: release keyboard and pointer routing now.
	gtk_widget_set_sensitive(log_pane,FALSE);
	gtk_widget_queue_allocate(gtk_widget_get_parent(log_pane));
	home_dock_notice_open(FALSE);on_region();
	animate_log(instant);
	return TRUE;
}
gboolean notice_log_close(void) {return notice_log_dismiss(FALSE);}

static char *selected,*selected_name;
void notice_log_begin(void) {
	GtkWidget *row=focused_row();
	restore_row_focus=opening_log || row || gtk_widget_has_focus(log_pane);
	restore_id=next_focus_id?next_focus_id:opening_log?0:active_id;
	if(row) focus_row(NULL);
	active_row=NULL;
	g_ptr_array_set_size(rows,0);
	g_clear_pointer(&selected,g_free);
	g_clear_pointer(&selected_name,g_free);
	guint index=gtk_drop_down_get_selected(GTK_DROP_DOWN(combo));
	if(locked_source) {
		selected=g_strdup(locked_source);
		selected_name=g_strdup(locked_label);
	} else if(!opening_log && index>0 && index<filter_ids->len) {
		selected=g_strdup(g_ptr_array_index(filter_ids,index));
		selected_name=g_strdup(gtk_string_list_get_string(filter_names,index));
	}
	repopulating=TRUE;
	gtk_string_list_splice(filter_names,0,filter_ids->len,NULL);
	g_ptr_array_set_size(filter_ids,0);
	gtk_string_list_append(filter_names,"All Nodes");
	g_ptr_array_add(filter_ids,g_strdup("@all"));
	GtkWidget *child;
	while((child=gtk_widget_get_first_child(group_list))) gtk_box_remove(GTK_BOX(group_list),child);
	last_group=last_app=NULL;
	unread_total=0;
}

static void notice_route(GtkDrawingArea *area,cairo_t *cr,int width,int height,gpointer data) {
	(void)width;(void)height;
	GtkWidget *route=GTK_WIDGET(area);
	GtkWidget *content=gtk_overlay_get_child(GTK_OVERLAY(gtk_widget_get_parent(route)));
	GtkWidget *header=gtk_widget_get_first_child(content);
	gboolean show_ship=GPOINTER_TO_INT(data);
	const double spine=16.5,port=34.5,bend=8;
	const unsigned dim=shell_mix(shell.focus,shell.glass,.42);
	double last_y=0,selected_y=0;
	graphene_rect_t bounds;
	cairo_set_line_width(cr,1);
	for(GtkWidget *app=gtk_widget_get_next_sibling(header);app;app=gtk_widget_get_next_sibling(app)) {
		GtkWidget *label=gtk_widget_get_first_child(app);
		if(!gtk_widget_compute_bounds(label,route,&bounds)) continue;
		double y=bounds.origin.y+bounds.size.height/2.;
		gboolean selected=gtk_widget_has_css_class(app,"notification-app-selected");
		last_y=y;
		if(selected) selected_y=y;
		shell_ink(cr,selected?shell.focus:dim,1);
		if(show_ship) {
			cairo_move_to(cr,spine,y-bend);
			cairo_line_to(cr,spine+bend,y);
			cairo_line_to(cr,port-2,y);
			cairo_stroke(cr);
		}
		struct shell_point outline[8];
		shell_octagon(outline,port,y-5.5,11,11,3);
		shell_contour(cr,outline,8,0);
		cairo_stroke(cr);
		if(selected) {
			shell_contour(cr,outline,8,2.5);
			cairo_fill(cr);
		}
	}
	if(!show_ship || !gtk_widget_compute_bounds(header,route,&bounds)) return;
	double center=bounds.origin.y+bounds.size.height/2.;
	double start=center+9;
	if(last_y>start+bend) {
		double split=selected_y?selected_y-bend:start;
		cairo_move_to(cr,spine,split);
		cairo_line_to(cr,spine,last_y-bend);
		shell_ink(cr,dim,1);
		cairo_stroke(cr);
		if(split>start) {
			cairo_move_to(cr,spine,start);
			cairo_line_to(cr,spine,split);
			shell_ink(cr,shell.focus,1);
			cairo_stroke(cr);
		}
	}
	systems_ship_mark_path(cr,spine,center,.16);
	shell_ink(cr,shell.header,1);
	cairo_fill_preserve(cr);
	shell_ink(cr,selected_y?shell.focus:dim,1);
	cairo_stroke(cr);
}

void notice_log_group(const char *source,const char *name,const char *ship_name,int unread,gboolean show_ship) {
	unread_total+=unread;
	gtk_string_list_append(filter_names,name);
	g_ptr_array_add(filter_ids,g_strdup(source));
	GtkWidget *g=gtk_overlay_new();
	GtkWidget *content=gtk_box_new(GTK_ORIENTATION_VERTICAL,0);
	gtk_overlay_set_child(GTK_OVERLAY(g),content);
	g_object_set_data_full(G_OBJECT(g),"source",g_strdup(source),g_free);
	g_object_set_data_full(G_OBJECT(g),"source-label",g_strdup(name),g_free);
	gtk_box_append(GTK_BOX(group_list),g);
	last_group=g;
	last_app=NULL;
	GtkWidget *row=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,6);
	gtk_widget_add_css_class(row,"notification-group-heading");
	gtk_box_append(GTK_BOX(content),row);
	GtkWidget *heading=label(ship_name,"notification-group");
	gtk_widget_set_hexpand(heading,TRUE);
	gtk_box_append(GTK_BOX(row),heading);
	if(unread) {
		char count[24];g_snprintf(count,sizeof count,"%d unread",unread);
		gtk_box_append(GTK_BOX(row),label(count,"notification-unread"));
	}
	GtkWidget *route=gtk_drawing_area_new();
	gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(route),48);
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(route),notice_route,GINT_TO_POINTER(show_ship),NULL);
	gtk_widget_set_halign(route,GTK_ALIGN_START);
	gtk_widget_set_can_target(route,FALSE);
	gtk_overlay_add_overlay(GTK_OVERLAY(g),route);
	g_object_set_data(G_OBJECT(g),"notice-route",route);
}

void notice_log_app(const char *name) {
	last_app=gtk_box_new(GTK_ORIENTATION_VERTICAL,0);
	GtkWidget *heading=label(name,"notification-app-heading");
	gtk_label_set_single_line_mode(GTK_LABEL(heading),TRUE);
	gtk_box_append(GTK_BOX(last_app),heading);
	gtk_box_append(GTK_BOX(gtk_overlay_get_child(GTK_OVERLAY(last_group))),last_app);
}
static void unread_mark(GtkDrawingArea *area,cairo_t *cr,int w,int h,gpointer data) {
	(void)area;(void)h;
	if(!GPOINTER_TO_INT(data)) return;
	shell_ink(cr,shell.focus,1);
	cairo_move_to(cr,w*.5,6.);
	cairo_line_to(cr,w*.5+2.5,8.5);
	cairo_line_to(cr,w*.5,11.);
	cairo_line_to(cr,w*.5-2.5,8.5);
	cairo_close_path(cr);
	cairo_fill(cr);
}

static void notice_text_free(gpointer value) {
	NoticeText *text=value;
	g_free(text->title);
	g_free(text->body);
	g_free(text->stamp);
	g_free(text);
}

void notice_log_row(guint id,const char *title,const char *body,const char *stamp,int unread) {
	if(!last_app) return;
	GtkWidget *row=gtk_grid_new();
	gtk_grid_set_column_spacing(GTK_GRID(row),6);
	gtk_widget_add_css_class(row,"notification-log-entry");
	GtkWidget *entry=analog_item_new(row);
	analog_item_set_inherit_backdrop(entry);
	gtk_widget_set_focusable(entry,TRUE);
	gtk_widget_set_margin_start(entry,31);
	GtkWidget *previous=gtk_widget_get_last_child(last_app);
	if(previous && !gtk_widget_has_css_class(previous,"notification-app-heading"))
		gtk_widget_set_margin_top(entry,8);
	g_object_set_data(G_OBJECT(entry),"notice-id",GUINT_TO_POINTER(id));
	g_object_set_data(G_OBJECT(entry),"notice-group",last_group);
	NoticeText *text=g_new(NoticeText,1);
	*text=(NoticeText){g_strdup(title),g_strdup(body),g_strdup(stamp),unread};
	g_object_set_data_full(G_OBJECT(entry),"notice-text",text,notice_text_free);
	g_signal_connect(entry,"notify::has-focus",G_CALLBACK(row_focus_changed),NULL);
	GtkGesture *click=gtk_gesture_click_new();
	gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(click),GDK_BUTTON_PRIMARY);
	g_signal_connect(click,"released",G_CALLBACK(row_clicked),NULL);
	gtk_widget_add_controller(entry,GTK_EVENT_CONTROLLER(click));
	gtk_box_append(GTK_BOX(last_app),entry);
	g_ptr_array_add(rows,entry);

	GtkWidget *mark=gtk_drawing_area_new();
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(mark),unread_mark,GINT_TO_POINTER(unread),NULL);
	gtk_widget_set_can_target(mark,FALSE);
	gtk_widget_set_size_request(mark,8,18);
	gtk_widget_set_valign(mark,GTK_ALIGN_START);
	gtk_grid_attach(GTK_GRID(row),mark,0,0,1,1);
	GtkWidget *heading=label(title,NULL);
	gtk_widget_set_hexpand(heading,TRUE);
	gtk_widget_set_valign(heading,GTK_ALIGN_START);
	gtk_label_set_single_line_mode(GTK_LABEL(heading),TRUE);
	gtk_grid_attach(GTK_GRID(row),heading,1,0,1,1);
	GtkWidget *time=label(stamp,"notification-reader-meta");
	gtk_label_set_ellipsize(GTK_LABEL(time),PANGO_ELLIPSIZE_NONE);
	gtk_label_set_single_line_mode(GTK_LABEL(time),TRUE);
	gtk_widget_set_valign(time,GTK_ALIGN_START);
	gtk_widget_set_margin_top(time,1);
	gtk_grid_attach(GTK_GRID(row),time,2,0,1,1);
	if(*body) {
		GtkWidget *message=label("","notification-reader-meta");
		gtk_label_set_single_line_mode(GTK_LABEL(message),TRUE);
		toast_text(message,body);
		gtk_grid_attach(GTK_GRID(row),message,1,1,2,1);
	}
}
void notice_log_end(void) {
	guint index=0;
	if(selected) for(guint i=1;i<filter_ids->len;i++)
		if(g_str_equal(selected,g_ptr_array_index(filter_ids,i))) {index=i;break;}
	if(selected && !index) {
		index=filter_ids->len;
		gtk_string_list_append(filter_names,selected_name);
		g_ptr_array_add(filter_ids,g_strdup(selected));
	}
	gtk_drop_down_set_selected(GTK_DROP_DOWN(combo),index);
	g_clear_pointer(&selected,g_free);
	g_clear_pointer(&selected_name,g_free);
	repopulating=FALSE;filter(GTK_DROP_DOWN(combo),NULL,NULL);
	GtkWidget *row=visible_row(restore_id);
	select_notice(row?row:visible_row(0));
	if(restore_row_focus && !reading) focus_row(active_row);
	home_dock_notice_count(unread_total);
}
void notice_toast_close(void) {
	if(!toast || !gtk_widget_get_visible(toast)) return;
	g_clear_handle_id(&toast_timer,g_source_remove);
	toast_id=toast_press_id=0;
	toast_approval.held=FALSE;
	gtk_widget_set_visible(dismiss_toast,FALSE);
	gtk_widget_set_visible(toast,FALSE);g_clear_pointer(&toast_node,g_free);on_region();
}
static gboolean toast_expire(gpointer unused) {(void)unused;toast_timer=0;notice_toast_close();return G_SOURCE_REMOVE;}
void notice_context(const char *node,int mode) {
	if(toast_node && (mode==2 || (mode==0 && !g_str_equal(toast_node,node)))) notice_toast_close();
}
void notice_show(guint id,const char *node,const char *source,const char *app,const char *stamp,const char *title,const char *body) {
	toast_id=id;
	gtk_widget_set_can_target(toast,id!=0);
	g_free(toast_node);toast_node=g_strdup(node);
	toast_source_text(source,app);
	gtk_label_set_text(GTK_LABEL(toast_stamp),stamp);
	toast_text(toast_title,title);
	toast_text(toast_body,body);
	gtk_widget_set_visible(toast_body,*body!=0);
	gtk_widget_set_visible(toast,TRUE);
	gtk_widget_set_visible(dismiss_toast,TRUE);
	notice_refresh_toast_approval();
	g_clear_handle_id(&toast_timer,g_source_remove);
	if(!toast_approval.held) toast_timer=g_timeout_add_seconds(5,toast_expire,NULL);
	on_region();
}
