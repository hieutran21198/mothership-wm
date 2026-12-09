//go:build linux && cgo && panel

// Window Rules: a mechanical settings plate that edits the float rules the
// WM applies when a toplevel maps. Go owns the saved file; this module keeps
// the table the WM was sent and one draft per plate (Home and Node).
#include "window-rules.h"
#include "generated-map-pointer.h"
#include "home-panel.h"
#include "map-pointer.h"
#include <stdlib.h>
#include <string.h>

extern char *panelSaveWindowRules(int count,char **apps,int *conditions,char **texts);

enum { RULES_MAX=32, RULE_APP_MAX=256, RULE_TEXT_MAX=512, CONDITIONS=4, CONDITION_IS=3 };
// Float actions for picked windows use serials Go never allocates.
enum { ACTION_SERIAL_BASE=0xf0000000u };

static const char *const condition_names[CONDITIONS]={"Any","Contains","Starts with","Is"};
static const char fields_error[]="Each rule needs an app ID, and title text unless the condition is Any.";

struct saved_rule { char app[RULE_APP_MAX]; int condition; char text[RULE_TEXT_MAX]; };
static struct saved_rule saved[RULES_MAX],incoming[RULES_MAX];
static int saved_count,incoming_count;

struct board;
struct row {
	struct board *board;
	GtkWidget *box,*app,*condition[CONDITIONS],*text;
	uint64_t picked;
};
struct board {
	GtkWidget *root,*list,*empty,*count,*error,*add,*pick,*save;
	gboolean node;
	void (*close)(gboolean saved);
	void (*conceal)(gboolean hidden);
	GPtrArray *rows;
};
static struct board boards[2];
static struct board *picking;
static uint32_t pick_serial,action_serial;

static GtkWidget *mechanical(const char *label,gboolean primary,GCallback callback,gpointer data) {
	GtkWidget *w=gtk_button_new_with_label(label);
	home_mechanical_button(w,primary);
	if(callback) g_signal_connect(w,"clicked",callback,data);
	return w;
}
static GtkWidget *caption(const char *text) {
	GtkWidget *label=gtk_label_new(text);
	gtk_widget_add_css_class(label,"window-rule-caption");
	gtk_label_set_xalign(GTK_LABEL(label),0);
	return label;
}
static gboolean blank(const char *s) {
	for(; s && *s; s++) if(!g_ascii_isspace(*s)) return FALSE;
	return TRUE;
}

static void board_status(struct board *b,const char *message) {
	gtk_label_set_text(GTK_LABEL(b->error),message);
	gtk_widget_set_visible(b->error,message && *message);
}
static void board_sync(struct board *b) {
	if(!b->root) return;
	guint n=b->rows->len;
	char count[32];
	g_snprintf(count,sizeof(count),"%u / %d · Float",n,RULES_MAX);
	gtk_label_set_text(GTK_LABEL(b->count),count);
	gtk_widget_set_visible(b->empty,n==0);
	gboolean ready=map_pointer_float_rules_available();
	gtk_widget_set_sensitive(b->add,n<RULES_MAX);
	gtk_widget_set_sensitive(b->pick,b->node && ready && n<RULES_MAX && !picking);
	gtk_widget_set_sensitive(b->save,ready);
}

static int row_condition(const struct row *r) {
	for(int i=0;i<CONDITIONS;i++)
		if(gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(r->condition[i]))) return i;
	return 0;
}
static void row_sync(struct row *r) {
	int condition=row_condition(r);
	gtk_widget_set_sensitive(r->text,condition!=0);
	gtk_entry_set_placeholder_text(GTK_ENTRY(r->text),condition?"Meet –":"any title");
	if(!condition) gtk_widget_remove_css_class(r->text,"error");
}
static void row_toggled(GtkToggleButton *button,gpointer data) {
	if(gtk_toggle_button_get_active(button)) row_sync(data);
}
static void field_changed(GtkEditable *field,gpointer data) {
	(void)data;
	gtk_widget_remove_css_class(GTK_WIDGET(field),"error");
}

static void board_remove(struct board *b,struct row *r) {
	guint index;
	if(!g_ptr_array_find(b->rows,r,&index)) return;
	gtk_box_remove(GTK_BOX(b->list),r->box);
	g_ptr_array_remove_index(b->rows,index);
	board_sync(b);
	if(b->rows->len) {
		struct row *next=g_ptr_array_index(b->rows,MIN(index,b->rows->len-1));
		gtk_widget_grab_focus(next->box);
	} else gtk_widget_grab_focus(b->add);
}
static void remove_clicked(GtkButton *button,gpointer data) {
	(void)button;
	struct row *r=data;
	board_remove(r->board,r);
}
static gboolean row_key(GtkEventControllerKey *controller,guint key,guint code,GdkModifierType mods,gpointer data) {
	(void)controller;(void)code;(void)mods;
	struct row *r=data;
	if((key==GDK_KEY_Delete || key==GDK_KEY_KP_Delete) && gtk_widget_has_focus(r->box)) {
		board_remove(r->board,r);
		return TRUE;
	}
	return FALSE;
}

static struct row *board_append(struct board *b,const char *app,int condition,const char *text,uint64_t picked) {
	struct row *r=g_new0(struct row,1);
	r->board=b;
	r->picked=picked;
	r->box=gtk_box_new(GTK_ORIENTATION_VERTICAL,6);
	gtk_widget_add_css_class(r->box,"window-rule-row");
	if(picked) gtk_widget_add_css_class(r->box,"window-rule-picked");
	gtk_widget_set_focusable(r->box,TRUE);
	gtk_accessible_update_property(GTK_ACCESSIBLE(r->box),GTK_ACCESSIBLE_PROPERTY_LABEL,"Window rule",
		GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,"Delete removes this rule from the draft",-1);
	GtkEventController *keys=gtk_event_controller_key_new();
	g_signal_connect(keys,"key-pressed",G_CALLBACK(row_key),r);
	gtk_widget_add_controller(r->box,keys);

	GtkWidget *top=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8);
	GtkWidget *column=gtk_box_new(GTK_ORIENTATION_VERTICAL,3),*head=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,6);
	gtk_widget_set_hexpand(column,TRUE);
	gtk_box_append(GTK_BOX(head),caption("APP ID"));
	if(picked) {
		GtkWidget *flag=gtk_label_new("· picked");
		gtk_widget_add_css_class(flag,"window-rule-flag");
		gtk_box_append(GTK_BOX(head),flag);
	}
	gtk_box_append(GTK_BOX(column),head);
	r->app=gtk_entry_new();
	gtk_entry_set_max_length(GTK_ENTRY(r->app),RULE_APP_MAX-1);
	gtk_entry_set_placeholder_text(GTK_ENTRY(r->app),"brave-browser");
	gtk_editable_set_text(GTK_EDITABLE(r->app),app?app:"");
	gtk_accessible_update_property(GTK_ACCESSIBLE(r->app),GTK_ACCESSIBLE_PROPERTY_LABEL,"App ID",-1);
	g_signal_connect(r->app,"changed",G_CALLBACK(field_changed),NULL);
	gtk_box_append(GTK_BOX(column),r->app);
	gtk_box_append(GTK_BOX(top),column);

	column=gtk_box_new(GTK_ORIENTATION_VERTICAL,3);
	gtk_box_append(GTK_BOX(column),caption("TITLE"));
	GtkWidget *latches=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,3);
	for(int i=0;i<CONDITIONS;i++) {
		r->condition[i]=gtk_toggle_button_new_with_label(condition_names[i]);
		if(i) gtk_toggle_button_set_group(GTK_TOGGLE_BUTTON(r->condition[i]),GTK_TOGGLE_BUTTON(r->condition[0]));
		home_mechanical_button(r->condition[i],FALSE);
		g_autofree char *name=g_strdup_printf("Title condition: %s",condition_names[i]);
		gtk_accessible_update_property(GTK_ACCESSIBLE(r->condition[i]),GTK_ACCESSIBLE_PROPERTY_LABEL,name,-1);
		gtk_box_append(GTK_BOX(latches),r->condition[i]);
	}
	gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(r->condition[CLAMP(condition,0,CONDITIONS-1)]),TRUE);
	for(int i=0;i<CONDITIONS;i++) g_signal_connect(r->condition[i],"toggled",G_CALLBACK(row_toggled),r);
	gtk_box_append(GTK_BOX(column),latches);
	gtk_box_append(GTK_BOX(top),column);

	GtkWidget *remove=mechanical("✕",FALSE,G_CALLBACK(remove_clicked),r);
	gtk_widget_set_valign(remove,GTK_ALIGN_END);
	gtk_accessible_update_property(GTK_ACCESSIBLE(remove),GTK_ACCESSIBLE_PROPERTY_LABEL,"Remove rule",-1);
	gtk_box_append(GTK_BOX(top),remove);
	gtk_box_append(GTK_BOX(r->box),top);

	column=gtk_box_new(GTK_ORIENTATION_VERTICAL,3);
	gtk_box_append(GTK_BOX(column),caption("TITLE TEXT"));
	r->text=gtk_entry_new();
	gtk_entry_set_max_length(GTK_ENTRY(r->text),RULE_TEXT_MAX-1);
	gtk_editable_set_text(GTK_EDITABLE(r->text),text?text:"");
	gtk_accessible_update_property(GTK_ACCESSIBLE(r->text),GTK_ACCESSIBLE_PROPERTY_LABEL,"Title text",
		GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,"Case-sensitive",-1);
	g_signal_connect(r->text,"changed",G_CALLBACK(field_changed),NULL);
	gtk_box_append(GTK_BOX(column),r->text);
	gtk_box_append(GTK_BOX(r->box),column);
	row_sync(r);

	gtk_box_append(GTK_BOX(b->list),r->box);
	g_ptr_array_add(b->rows,r);
	board_sync(b);
	return r;
}

static void board_clear(struct board *b) {
	for(guint i=0;i<b->rows->len;i++) {
		struct row *r=g_ptr_array_index(b->rows,i);
		gtk_box_remove(GTK_BOX(b->list),r->box);
	}
	g_ptr_array_set_size(b->rows,0);
}

static void add_clicked(GtkButton *button,gpointer data) {
	(void)button;
	struct board *b=data;
	if(b->rows->len>=RULES_MAX) return;
	struct row *r=board_append(b,"",0,"",0);
	board_status(b,"");
	gtk_widget_grab_focus(r->app);
}

static void cancel_clicked(GtkButton *button,gpointer data) {
	(void)button;
	struct board *b=data;
	if(picking==b) return;
	b->close(FALSE);
}

static void pick_clicked(GtkButton *button,gpointer data) {
	(void)button;
	struct board *b=data;
	if(picking || !b->node || b->rows->len>=RULES_MAX) return;
	if(++pick_serial==0) pick_serial=1;
	board_status(b,"");
	if(!map_pointer_window_rule_pick(pick_serial)) {
		board_status(b,"Window picking is unavailable.");
		return;
	}
	picking=b;
	board_sync(b);
	b->conceal(TRUE);
}

void window_rules_pick_result(uint32_t serial,uint32_t status,uint64_t id,const char *app,const char *title) {
	struct board *b=picking;
	if(!b || serial!=pick_serial) return;
	picking=NULL;
	b->conceal(FALSE);
	board_sync(b);
	if(status==MOTHERSHIP_MAP_POINTER_V1_WINDOW_RULE_PICK_STATUS_PICKED && app && *app) {
		if(b->rows->len>=RULES_MAX) {
			board_status(b,"At most 32 rules can be saved.");
			return;
		}
		// A picked window starts as an exact title match; an untitled one
		// can only match by app ID.
		int condition=title && *title?CONDITION_IS:0;
		struct row *r=board_append(b,app,condition,condition?title:"",id);
		gtk_widget_grab_focus(r->condition[condition]);
	} else if(status==MOTHERSHIP_MAP_POINTER_V1_WINDOW_RULE_PICK_STATUS_PICKED) {
		board_status(b,"That window has no app ID, so no rule can match it.");
		gtk_widget_grab_focus(b->pick);
	} else if(status==MOTHERSHIP_MAP_POINTER_V1_WINDOW_RULE_PICK_STATUS_UNAVAILABLE) {
		board_status(b,"There is no app window to pick in this Node.");
		gtk_widget_grab_focus(b->pick);
	} else gtk_widget_grab_focus(b->pick);
}

void window_rules_disconnected(void) {
	struct board *b=picking;
	if(!b) return;
	picking=NULL;
	b->conceal(FALSE);
	board_sync(b);
}

static void save_clicked(GtkButton *button,gpointer data) {
	(void)button;
	struct board *b=data;
	if(picking || !map_pointer_float_rules_available()) return;
	guint n=b->rows->len;
	char *apps[RULES_MAX],*texts[RULES_MAX];
	int conditions[RULES_MAX];
	GtkWidget *first=NULL;
	for(guint i=0;i<n && i<RULES_MAX;i++) {
		struct row *r=g_ptr_array_index(b->rows,i);
		apps[i]=(char *)gtk_editable_get_text(GTK_EDITABLE(r->app));
		texts[i]=(char *)gtk_editable_get_text(GTK_EDITABLE(r->text));
		conditions[i]=row_condition(r);
		if(blank(apps[i])) {
			gtk_widget_add_css_class(r->app,"error");
			if(!first) first=r->app;
		}
		if(conditions[i] && blank(texts[i])) {
			gtk_widget_add_css_class(r->text,"error");
			if(!first) first=r->text;
		}
	}
	if(first) {
		board_status(b,fields_error);
		gtk_widget_grab_focus(first);
		return;
	}
	// Go writes the file and pushes the saved table back to this module.
	char *error=panelSaveWindowRules((int)MIN(n,(guint)RULES_MAX),apps,conditions,texts);
	if(error) {
		board_status(b,error);
		free(error);
		return;
	}
	// The picked window floats now, as the Float button would.
	for(guint i=0;i<n;i++) {
		struct row *r=g_ptr_array_index(b->rows,i);
		if(!r->picked) continue;
		if(++action_serial==0) action_serial=1;
		map_pointer_float_window(ACTION_SERIAL_BASE|(action_serial&0x0fffffffu),r->picked);
	}
	board_status(b,"");
	b->close(TRUE);
}

GtkWidget *window_rules_new(gboolean node,void (*close)(gboolean saved),void (*conceal)(gboolean hidden)) {
	struct board *b=&boards[node?1:0];
	b->node=node;
	b->close=close;
	b->conceal=conceal;
	b->rows=g_ptr_array_new_with_free_func(g_free);
	b->root=gtk_box_new(GTK_ORIENTATION_VERTICAL,9);
	gtk_widget_add_css_class(b->root,"shell-settings-content");
	gtk_widget_add_css_class(b->root,"window-rules");

	GtkWidget *header=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8),*title=gtk_label_new("WINDOW RULES");
	gtk_widget_add_css_class(title,"shell-settings-title");
	gtk_widget_set_halign(title,GTK_ALIGN_START);
	gtk_widget_set_hexpand(title,TRUE);
	gtk_box_append(GTK_BOX(header),title);
	b->count=gtk_label_new("");
	gtk_widget_add_css_class(b->count,"shell-settings-hint");
	gtk_box_append(GTK_BOX(header),b->count);
	GtkWidget *esc=mechanical("Esc",FALSE,G_CALLBACK(cancel_clicked),b);
	gtk_accessible_update_property(GTK_ACCESSIBLE(esc),GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,"Back to Settings without saving",-1);
	gtk_box_append(GTK_BOX(header),esc);
	gtk_box_append(GTK_BOX(b->root),header);
	gtk_box_append(GTK_BOX(b->root),gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));

	GtkWidget *hint=gtk_label_new("Matching windows open floating in Flow. App ID matches exactly; "
		"title text is case-sensitive. Open windows keep their place.");
	gtk_widget_add_css_class(hint,"shell-settings-hint");
	gtk_label_set_wrap(GTK_LABEL(hint),TRUE);
	gtk_label_set_xalign(GTK_LABEL(hint),0);
	gtk_box_append(GTK_BOX(b->root),hint);

	GtkWidget *scroll=gtk_scrolled_window_new();
	gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll),GTK_POLICY_NEVER,GTK_POLICY_AUTOMATIC);
	gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(scroll),TRUE);
	gtk_scrolled_window_set_max_content_height(GTK_SCROLLED_WINDOW(scroll),300);
	gtk_widget_set_vexpand(scroll,TRUE);
	GtkWidget *content=gtk_box_new(GTK_ORIENTATION_VERTICAL,7);
	b->list=gtk_box_new(GTK_ORIENTATION_VERTICAL,7);
	gtk_box_append(GTK_BOX(content),b->list);
	b->empty=gtk_label_new(node?"No rules yet. Pick a window or add a rule.":
		"No rules yet. Add a rule, or open a Node to pick a window.");
	gtk_widget_add_css_class(b->empty,"shell-settings-hint");
	gtk_widget_add_css_class(b->empty,"window-rules-empty");
	gtk_box_append(GTK_BOX(content),b->empty);
	gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll),content);
	gtk_box_append(GTK_BOX(b->root),scroll);

	b->error=gtk_label_new("");
	gtk_widget_add_css_class(b->error,"shell-settings-hint");
	gtk_widget_add_css_class(b->error,"window-rules-error");
	gtk_label_set_wrap(GTK_LABEL(b->error),TRUE);
	gtk_label_set_xalign(GTK_LABEL(b->error),0);
	gtk_widget_set_visible(b->error,FALSE);
	gtk_box_append(GTK_BOX(b->root),b->error);
	gtk_box_append(GTK_BOX(b->root),gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));

	GtkWidget *footer=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,6),*space=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,0);
	b->add=mechanical("+ Add rule",FALSE,G_CALLBACK(add_clicked),b);
	gtk_box_append(GTK_BOX(footer),b->add);
	b->pick=mechanical("⌖ Pick window",FALSE,G_CALLBACK(pick_clicked),b);
	gtk_accessible_update_property(GTK_ACCESSIBLE(b->pick),GTK_ACCESSIBLE_PROPERTY_LABEL,"Pick window",
		GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,node?"Click a window, or Tab to it and press Enter; Esc cancels":
		"Open a Node to pick a window",-1);
	gtk_box_append(GTK_BOX(footer),b->pick);
	if(!node) {
		GtkWidget *pick_hint=gtk_label_new("Open a Node to pick a window.");
		gtk_widget_add_css_class(pick_hint,"shell-settings-hint");
		gtk_label_set_ellipsize(GTK_LABEL(pick_hint),PANGO_ELLIPSIZE_END);
		gtk_box_append(GTK_BOX(footer),pick_hint);
	}
	gtk_widget_set_hexpand(space,TRUE);
	gtk_box_append(GTK_BOX(footer),space);
	gtk_box_append(GTK_BOX(footer),mechanical("Cancel",FALSE,G_CALLBACK(cancel_clicked),b));
	b->save=mechanical("Save",TRUE,G_CALLBACK(save_clicked),b);
	gtk_box_append(GTK_BOX(footer),b->save);
	gtk_box_append(GTK_BOX(b->root),footer);

	GtkWidget *keys=gtk_label_new("Tab moves · Delete removes the focused rule · Esc returns to Settings");
	gtk_widget_add_css_class(keys,"shell-settings-hint");
	gtk_widget_add_css_class(keys,"window-rules-keys");
	gtk_label_set_wrap(GTK_LABEL(keys),TRUE);
	gtk_label_set_xalign(GTK_LABEL(keys),0);
	gtk_box_append(GTK_BOX(b->root),keys);
	board_sync(b);
	return b->root;
}

static struct board *board_for(GtkWidget *root) {
	for(int i=0;i<2;i++) if(boards[i].root && boards[i].root==root) return &boards[i];
	return NULL;
}

// Open loads the saved table into a fresh draft.
void window_rules_open(GtkWidget *root) {
	struct board *b=board_for(root);
	if(!b || picking) return;
	board_clear(b);
	for(int i=0;i<saved_count;i++) board_append(b,saved[i].app,saved[i].condition,saved[i].text,0);
	board_status(b,map_pointer_float_rules_available()?"":"Window Rules need a Mothership WM that supports them.");
	board_sync(b);
	if(b->rows->len) gtk_widget_grab_focus(((struct row *)g_ptr_array_index(b->rows,0))->box);
	else gtk_widget_grab_focus(b->add);
}

gboolean window_rules_escape(void) {
	for(int i=0;i<2;i++) {
		struct board *b=&boards[i];
		if(b->root && picking!=b && gtk_widget_is_visible(b->root)) {
			b->close(FALSE);
			return TRUE;
		}
	}
	return FALSE;
}

void window_rules_clear(void) {
	incoming_count=0;
}
void window_rules_add(const char *app,int condition,const char *text) {
	if(incoming_count>=RULES_MAX || !app || !*app || condition<0 || condition>=CONDITIONS) return;
	struct saved_rule *r=&incoming[incoming_count++];
	g_strlcpy(r->app,app,sizeof(r->app));
	r->condition=condition;
	g_strlcpy(r->text,condition && text?text:"",sizeof(r->text));
}
void window_rules_loaded(void) {
	memcpy(saved,incoming,sizeof(saved[0])*(size_t)incoming_count);
	saved_count=incoming_count;
	window_rules_push();
}

// The WM keeps no rules across a restart; send the table after each
// authentication and after each save.
void window_rules_push(void) {
	if(map_pointer_float_rules_available()) {
		map_pointer_float_rules_begin();
		for(int i=0;i<saved_count;i++) map_pointer_float_rule(saved[i].app,(uint32_t)saved[i].condition,saved[i].text);
		map_pointer_float_rules_commit();
	}
	for(int i=0;i<2;i++) board_sync(&boards[i]);
}
