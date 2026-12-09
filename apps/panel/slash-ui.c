//go:build linux && cgo && panel

#include <stdlib.h>
#include "slash-ui.h"
#include "analog-glass.h"
#include "app-grid.h"
#include "home-panel.h"
#include "map-fleet.h"
#include "map-guide.h"
#include "map_hud.h"
#include "map-pointer.h"
#include "overlay-unfold.h"
#include "screenshot.h"
#include "shell-type.h"

#define SLASH_TYPE_BOX (slash_box_get_type())
G_DECLARE_FINAL_TYPE(SlashBox,slash_box,SLASH,BOX,GtkBox)
struct _SlashBox { GtkBox parent; };
G_DEFINE_TYPE(SlashBox,slash_box,GTK_TYPE_BOX)

static struct overlay_unfold unfold;
static guint unfold_tick;

static void slash_box_snapshot(GtkWidget *widget,GtkSnapshot *snapshot) {
	if(unfold.progress<=0.) return;
	if(unfold.progress<1.)
		overlay_unfold_clip(snapshot,widget,gtk_widget_get_width(widget)/2.,unfold.progress);
	GTK_WIDGET_CLASS(slash_box_parent_class)->snapshot(widget,snapshot);
	if(unfold.progress<1.) gtk_snapshot_pop(snapshot);
}
static void slash_box_class_init(SlashBoxClass *klass) {
	GTK_WIDGET_CLASS(klass)->snapshot=slash_box_snapshot;
}
static void slash_box_init(SlashBox *box) {
	gtk_box_set_spacing(GTK_BOX(box),9);
}

enum slash_kind {
	MODULE_APPS,MODULE_NODES,MODULE_WINDOWS,MODULE_MISSIONS,MODULE_SYSTEMS,
	MODULE_NOTIFICATIONS,MODULE_SETTINGS,MODULE_SCREENSHOT,MODULE_CALENDAR,MODULE_TELEMETRY,
	COMMAND_GENERIC,RESULT_APP,RESULT_WINDOW
};
struct slash_command {
	char **fields,**params;
	// key is the binding that runs the command in this view, or "".
	const char *path,*description,*scope,*usage,*confirmation,*key;
	// remote: a Home-only command listed in a Node. Running it returns Home first.
	gboolean remote;
};
static const char *const REMOTE_DETAIL="Returns Home";
enum { ROW_COUNT=5, ROW_HEIGHT=48, WIDTH_CAP=480 };
enum { TERM_HEIGHT=26, TERM_SEP=16, TERM_MAX=200 };
// The glyph well sits 6 px inside the prompt pane on three sides; its cut is
// the parallel inset of the pane's 9 px corner at that gap.
enum { PROMPT_GAP=6, POCKET_SIZE=32, ENTER_WIDTH=40, ENTER_HEIGHT=18 };
static const double POCKET_CUT=9-PROMPT_GAP*(2-G_SQRT2);
struct suggestion {
	enum slash_kind kind;
	char *name,*detail,*path,*args[2],*chip;
	GDesktopAppInfo *app;
	GtkWidget *item;
	const struct slash_command *command;
	gboolean ready;
};
// One live window from the WM, joined with its Node by the Shell service.
// Titles stay in this process and are never logged or saved.
struct window_row { guint64 id; int key; char *node,*title,*app; GDesktopAppInfo *info; };
static GtkWidget *root,*entry,*list,*empty,*term_box,*scope_label,*enter_key;
static GPtrArray *catalog,*results,*commands;
// Selected terms are chips. Their values are kept separate from the label
// when an app or window is addressed by ID.
static GPtrArray *terms;
static char **node_names,*last_chip,*current_scope;
static gboolean default_available,showing_help;
static void (*close_slash)(void);
static void (*notify_region)(void);
static int chosen,first,limit=ROW_COUNT;
static gboolean composing,tab_held,enter_held,filling;
static char *command_message,*confirm_arg;
static const struct slash_command *confirm_command;
static guint64 node_serial,node_request;
static GPtrArray *window_rows;
static GString *window_buffer;
static guint32 window_serial,window_waiting;
static gboolean window_unavailable;
extern char *panelSlashCommands(void);
extern void panelSlashRun(char *,char *,char *,uint64_t,int);
extern char *panelSlashWindowRows(char *,int);
extern char *panelSlashAgentRows(char *);
gboolean panel_request_window_list(uint32_t serial);
static void refresh(void);

static void suggestion_free(gpointer p) {
	struct suggestion *s=p;
	g_free(s->name);g_free(s->detail);g_free(s->path);
	g_free(s->args[0]);g_free(s->args[1]);g_free(s->chip);g_free(s);
}
static void window_row_free(gpointer p) {
	struct window_row *w=p;
	g_free(w->node);g_free(w->title);g_free(w->app);g_free(w);
}
// Forget any earlier list; a late answer to an older serial is ignored.
static void windows_reset(void) {
	g_clear_pointer(&window_rows,g_ptr_array_unref);
	if(window_buffer) g_string_truncate(window_buffer,0);
	window_waiting=0;
	window_unavailable=FALSE;
	if(++window_serial==0) ++window_serial;
}
static void windows_request(void) {
	if(window_rows || window_waiting || window_unavailable) return;
	if(!window_buffer) window_buffer=g_string_new(NULL);
	g_string_truncate(window_buffer,0);
	if(panel_request_window_list(window_serial)) window_waiting=window_serial;
	else window_unavailable=TRUE;
}
static GDesktopAppInfo *catalog_app(const char *app_id) {
	if(!app_id || !*app_id || !catalog) return NULL;
	g_autofree char *desktop=g_strconcat(app_id,".desktop",NULL);
	for(guint i=0;i<catalog->len;i++) {
		GDesktopAppInfo *a=g_ptr_array_index(catalog,i);
		const char *id=g_app_info_get_id(G_APP_INFO(a));
		const char *wm_class=g_desktop_app_info_get_startup_wm_class(a);
		if(g_strcmp0(id,desktop)==0 || g_strcmp0(wm_class,app_id)==0) return a;
	}
	return NULL;
}

static gboolean match(const char *name,const char *term,gboolean prefix) {
	g_autofree char *folded=g_utf8_casefold(name,-1);
	return prefix?g_str_has_prefix(folded,term):strstr(folded,term)!=NULL;
}
static gboolean matches_app(GDesktopAppInfo *info,const char *term) {
	GAppInfo *app=G_APP_INFO(info);
	return match(g_app_info_get_display_name(app),term,FALSE) ||
		match(g_app_info_get_id(app),term,FALSE);
}
static enum slash_kind command_glyph(const char *path) {
	// Icons are a presentation choice. The catalog owns names and actions.
	static const struct {const char *prefix;enum slash_kind kind;} icons[]={
		{"apps",MODULE_APPS},{"nodes",MODULE_NODES},{"layout",MODULE_NODES},{"volume",MODULE_NODES},
		{"windows",MODULE_WINDOWS},{"missions",MODULE_MISSIONS},{"systems",MODULE_SYSTEMS},
		{"notices",MODULE_NOTIFICATIONS},{"settings",MODULE_SETTINGS},
		{"screenshot",MODULE_SCREENSHOT},{"calendar",MODULE_CALENDAR},{"telemetry",MODULE_TELEMETRY}
	};
	for(guint i=0;i<G_N_ELEMENTS(icons);i++) {
		size_t length=strlen(icons[i].prefix);
		if(strncmp(path,icons[i].prefix,length)==0 && (!path[length] || path[length]==' '))
			return icons[i].kind;
	}
	return COMMAND_GENERIC;
}

static void command_free(gpointer data) {
	struct slash_command *command=data;
	g_strfreev(command->fields);
	g_strfreev(command->params);
	g_free(command);
}

static void load_commands(void) {
	g_ptr_array_set_size(commands,0);
	g_autofree char *catalog_text=panelSlashCommands();
	g_auto(GStrv) lines=g_strsplit(catalog_text,"\n",-1);
	g_auto(GStrv) context=g_strsplit(lines[0],"\t",2);
	g_free(current_scope);
	current_scope=g_strdup(context[0]);
	default_available=g_strcmp0(context[1],"true")==0;
	for(guint i=1;lines[i] && *lines[i];i++) {
		char **fields=g_strsplit(lines[i],"\t",8);
		if(g_strv_length(fields)!=8) {g_strfreev(fields);continue;}
		struct slash_command *cmd=g_new0(struct slash_command,1);
		cmd->fields=fields;
		cmd->path=fields[0];cmd->description=fields[1];cmd->params=g_strsplit(fields[2],",",-1);
		cmd->scope=fields[3];cmd->usage=fields[4];cmd->confirmation=fields[5];cmd->key=fields[6];
		cmd->remote=*fields[7]!=0;
		g_ptr_array_add(commands,cmd);
	}
}

static struct suggestion *add_row(enum slash_kind kind,const char *label,const char *path,
		const struct slash_command *cmd,const char *first_arg,const char *second_arg,gboolean ready) {
	struct suggestion *row=g_new0(struct suggestion,1);
	*row=(struct suggestion){.kind=kind,.name=g_strdup(label),.path=g_strdup(path),
		.command=cmd,.args={g_strdup(first_arg),g_strdup(second_arg)},.ready=ready};
	g_ptr_array_add(results,row);
	return row;
}

static gboolean path_match(const char *query,const char *path) {
	size_t len=strlen(path);
	return g_ascii_strncasecmp(query,path,len)==0 && (!query[len] || query[len]==' ');
}

static gboolean optional(const char *arg) {
	return g_str_has_suffix(arg,"?");
}

// Add the next path term for each matching registry entry. Deduplicate
// intermediate groups, keeping their original order in the registry.
static void add_paths(const char *query,gboolean complete_only) {
	const char *end=strrchr(query,' ');
	size_t start=end?(size_t)(end-query)+1:0;
	size_t length=strlen(query);
	for(guint i=0;i<commands->len;i++) {
		const struct slash_command *cmd=g_ptr_array_index(commands,i);
		if(g_ascii_strncasecmp(cmd->path,query,length)!=0) continue;
		// The empty prompt of a Node lists what applies there; typing finds the rest.
		if(cmd->remote && !length) continue;
		const char *word=cmd->path+start;
		const char *next=strchr(word,' ');
		g_autofree char *path=next?g_strndup(cmd->path,next-cmd->path):g_strdup(cmd->path);
		gboolean seen=FALSE;
		for(guint j=0;j<results->len;j++) {
			struct suggestion *row=g_ptr_array_index(results,j);
			if(g_strcmp0(row->path,path)!=0) continue;
			if(!next) {
				row->command=cmd;
				row->ready=!complete_only && (!cmd->params[0] || optional(cmd->params[0]));
				if(cmd->remote) {g_free(row->detail);row->detail=g_strdup(REMOTE_DETAIL);}
				else if(*cmd->key && !row->detail) row->detail=g_strdup(cmd->key);
			}
			seen=TRUE;
			break;
		}
		if(seen) continue;
		const char *label=path+start;
		// IM-1: a command's row carries the key that runs it.
		struct suggestion *row=add_row(command_glyph(path),label,path,next?NULL:cmd,NULL,NULL,
			!next && !complete_only && (!cmd->params[0] || optional(cmd->params[0])));
		if(!next && cmd->remote) row->detail=g_strdup(REMOTE_DETAIL);
		else if(!next && *cmd->key) row->detail=g_strdup(cmd->key);
	}
}

static const struct slash_command *find_command(const char *path) {
	for(guint i=0;i<commands->len;i++) {
		const struct slash_command *cmd=g_ptr_array_index(commands,i);
		if(g_str_equal(path,cmd->path)) return cmd;
	}
	return NULL;
}

static void slot_rows(const struct slash_command *cmd,const char *query) {
	for(unsigned slot=1;slot<=9;slot++) {
		if(slot==1 && !default_available) continue;
		char number[2]={(char)('0'+slot),0};
		const char *name=slot==1?"Default Node":map_hud_shortcut(slot);
		if(!name || (*query && !g_str_equal(query,number))) continue;
		if(*query) chosen=(int)results->len;
		// A numbered row passes the Node's name, so a Node called "2" cannot shadow it.
		struct suggestion *row=add_row(MODULE_NODES,name,cmd->path,cmd,slot==1?number:name,NULL,TRUE);
		row->detail=g_strdup(number);
	}
}

static void node_rows(const struct slash_command *cmd,const char *first_arg,const char *query,gboolean ready) {
	g_autofree char *fold=g_utf8_casefold(query,-1);
	for(guint i=0;node_names && node_names[i];i++) {
		const char *node=node_names[i];
		if(!*node || !match(node,fold,FALSE)) continue;
		if(g_str_equal(node,query)) chosen=(int)results->len;
		add_row(MODULE_NODES,node,cmd->path,cmd,first_arg?first_arg:node,first_arg?node:NULL,ready);
	}
}

static gboolean window_id(const char *query) {
	return *query && strspn(query,"0123456789")==strlen(query);
}

static void window_results(const struct slash_command *cmd,const char *first,const char *query) {
	windows_request();
	g_autofree char *term=g_utf8_casefold(query,-1);
	gboolean within_node=g_str_equal(cmd->scope,"Node");
	for(int pass=0;window_rows && pass<2;pass++)
		for(guint i=0;i<window_rows->len;i++) {
			struct window_row *w=g_ptr_array_index(window_rows,i);
			if(within_node && (current_scope && *current_scope ?
					w->key==1 || g_strcmp0(w->node,current_scope)!=0 : w->key!=1)) continue;
			if(g_str_equal(cmd->path,"windows") && w->key==1 && !default_available) continue;
			const char *app_name=w->info?g_app_info_get_display_name(G_APP_INFO(w->info)):"";
			char id[32];
			g_snprintf(id,sizeof(id),"%" G_GUINT64_FORMAT,w->id);
			gboolean direct=g_str_equal(id,query);
			gboolean prefix=direct || match(w->title,term,TRUE) || match(w->app,term,TRUE) || match(app_name,term,TRUE);
			gboolean any=prefix || match(w->title,term,FALSE) || match(w->app,term,FALSE) || match(app_name,term,FALSE);
			if(!any || prefix!=(pass==0)) continue;
			const char *title=*w->title?w->title:*app_name?app_name:*w->app?w->app:"Window";
			if(direct) chosen=(int)results->len;
			struct suggestion *row=add_row(RESULT_WINDOW,title,cmd->path,cmd,first?first:id,first?id:NULL,TRUE);
			row->app=w->info;
			row->chip=g_strdup(title);
			row->detail=w->key?g_strdup_printf("%s · %d",w->node,w->key):g_strdup(w->node);
		}
}

static const char *form_rows(const struct slash_command *cmd,const char *query) {
	const char *param=cmd->params[0];
	if(!param) return "No matching command.";
	g_autofree char *first=NULL;
	const char *space=cmd->params[1]?strchr(query,' '):NULL;
	if(space) {
		first=g_strndup(query,space-query);
		query=space+1;
		param=cmd->params[1];
	}
	g_autofree char *value=g_strdup(query);
	g_strchomp(value);
	const gboolean maybe=optional(param);
	g_autofree char *type=maybe?g_strndup(param,strlen(param)-1):g_strdup(param);
	const gboolean ready=first || !cmd->params[1] || optional(cmd->params[1]);
	if(maybe && !*value && (first || results->len==0))
		add_row(command_glyph(cmd->path),cmd->path,cmd->path,cmd,first,NULL,TRUE);
	if(g_str_equal(type,"app")) {
		g_autofree char *fold=g_utf8_casefold(value,-1);
		for(guint i=0;i<catalog->len;i++) {
			GDesktopAppInfo *app=g_ptr_array_index(catalog,i);
			if(!matches_app(app,fold)) continue;
			const char *id=g_app_info_get_id(G_APP_INFO(app));
			const char *name=g_app_info_get_display_name(G_APP_INFO(app));
			if(g_str_equal(id,value)) chosen=(int)results->len;
			struct suggestion *row=add_row(RESULT_APP,name,cmd->path,cmd,id,NULL,TRUE);
			row->app=app;row->chip=g_strdup(name);
		}
		return "No matching apps.";
	}
	if(g_str_equal(type,"window")) {
		window_results(cmd,first,value);
		if(window_id(value) && !results->len)
			add_row(MODULE_WINDOWS,value,cmd->path,cmd,first?first:value,first?value:NULL,TRUE);
		return window_unavailable?"Window search needs a newer Mothership compositor.":
			window_waiting?"Scanning windows…":*value?"No matching windows.":"No open windows.";
	}
	if(g_str_equal(type,"slot") || g_str_equal(type,"node-or-slot")) {
		slot_rows(cmd,value);
		if(*value && g_str_equal(type,"node-or-slot") && !window_id(value)) {
			const struct slash_command *connect=find_command("nodes connect");
			if(connect) node_rows(connect,NULL,value,TRUE);
		}
		if(*value && window_id(value) && !results->len)
			add_row(MODULE_NODES,value,cmd->path,cmd,value,NULL,TRUE);
		return "Choose a Node number from 1 to 9.";
	}
	if(g_str_equal(type,"node")) {
		node_rows(cmd,first,value,ready);
		return "No matching Nodes.";
	}
	if(g_str_equal(type,"agent")) {
		// The Shell service lists the agents this command can name as
		// "id\tdescription" lines from desktopd state.
		g_autofree char *text=panelSlashAgentRows((char *)cmd->path);
		g_auto(GStrv) lines=g_strsplit(text?text:"","\n",-1);
		g_autofree char *fold=g_utf8_casefold(value,-1);
		for(guint i=0;lines[i];i++) {
			char *tab=strchr(lines[i],'\t');
			if(!tab) continue;
			*tab=0;
			const char *id=lines[i],*note=tab+1;
			if(!match(id,fold,FALSE) && !match(note,fold,FALSE)) continue;
			if(g_str_equal(id,value)) chosen=(int)results->len;
			struct suggestion *row=add_row(COMMAND_GENERIC,note,cmd->path,cmd,first?first:id,first?id:NULL,ready);
			row->chip=g_strdup(id);
			row->detail=g_strdup(id);
		}
		return "No agent matches this command.";
	}
	if(strchr(type,'|')) {
		g_auto(GStrv) choices=g_strsplit(type,"|",-1);
		for(guint i=0;choices[i];i++) {
			if(g_ascii_strncasecmp(choices[i],value,strlen(value))!=0) continue;
			if(g_ascii_strcasecmp(choices[i],value)==0) chosen=(int)results->len;
			add_row(command_glyph(cmd->path),choices[i],cmd->path,cmd,first?first:choices[i],first?choices[i]:NULL,ready);
		}
		return "Choose a value from the list.";
	}
	if(*value)
		add_row(command_glyph(cmd->path),value,cmd->path,cmd,first?first:value,first?value:NULL,TRUE);
	return g_str_equal(type,"name")?"Type a Node name.":cmd->usage;
}

static void help_rows(const char *query) {
	g_autofree char *fold=g_utf8_casefold(query,-1);
	for(guint i=0;i<commands->len;i++) {
		const struct slash_command *cmd=g_ptr_array_index(commands,i);
		if(!match(cmd->path,fold,FALSE)) continue;
		g_autofree char *label=g_strdup_printf("/%s",cmd->usage);
		struct suggestion *row=add_row(command_glyph(cmd->path),label,cmd->path,cmd,NULL,NULL,FALSE);
		// The key where the command has one, else where it applies.
		row->detail=g_strdup(cmd->remote?REMOTE_DETAIL:*cmd->key?cmd->key:cmd->scope);
	}
}

static void glyph(GtkDrawingArea *area,cairo_t *cr,int w,int h,gpointer data) {
	(void)area;
	enum slash_kind kind=GPOINTER_TO_INT(data);
	cairo_translate(cr,w*.5,h*.5);
	shell_ink(cr,shell_mix(shell.focus,shell.text,.4),1);
	cairo_set_line_width(cr,1.45);
	cairo_set_line_join(cr,CAIRO_LINE_JOIN_ROUND);
	cairo_set_line_cap(cr,CAIRO_LINE_CAP_ROUND);
	if(kind==MODULE_APPS) {
		cairo_translate(cr,-12,-12);
		home_apps_glyph(cr);
	} else if(kind==MODULE_NODES) {
		cairo_scale(cr,.79,.79);
		cairo_move_to(cr,fleet_node_glyph[0].x,fleet_node_glyph[0].y);
		for(unsigned i=1;i<FLEET_COUNT(fleet_node_glyph);i++) cairo_line_to(cr,fleet_node_glyph[i].x,fleet_node_glyph[i].y);
		cairo_close_path(cr);cairo_move_to(cr,0,-4);cairo_line_to(cr,0,3);
	} else if(kind==MODULE_WINDOWS) {
		cairo_rectangle(cr,-7,-4,10,8);
		cairo_move_to(cr,-3,-4);cairo_line_to(cr,-3,-7);cairo_line_to(cr,7,-7);
		cairo_line_to(cr,7,1);cairo_line_to(cr,3,1);
	} else if(kind==MODULE_MISSIONS) {
		// Three timeline bars.
		cairo_move_to(cr,-7,-4);cairo_line_to(cr,1,-4);
		cairo_move_to(cr,-3,0);cairo_line_to(cr,7,0);
		cairo_move_to(cr,-7,4);cairo_line_to(cr,-1,4);
	} else if(kind==MODULE_SYSTEMS) {
		// Systems: three control tracks, like the dock button.
		for(int k=0;k<3;k++) {
			double x=-5+5*k,knob=k==0?2:k==1?-3:4;
			cairo_move_to(cr,x,-7);cairo_line_to(cr,x,knob-1.6);
			cairo_move_to(cr,x,knob+1.6);cairo_line_to(cr,x,7);
			cairo_rectangle(cr,x-2,knob-1.6,4,3.2);
		}
	} else if(kind==MODULE_NOTIFICATIONS) {
		cairo_move_to(cr,-7,4);cairo_curve_to(cr,-4,2,-5,-1,-4,-4);
		cairo_curve_to(cr,-3,-8,3,-8,4,-4);cairo_curve_to(cr,5,-1,4,2,7,4);
		cairo_close_path(cr);cairo_new_sub_path(cr);cairo_arc(cr,0,4,2,0,G_PI);
	} else if(kind==MODULE_CALENDAR) {
		// A month page: two binding rings over a ruled sheet.
		cairo_rectangle(cr,-7,-5,14,12);
		cairo_move_to(cr,-7,-1);cairo_line_to(cr,7,-1);
		cairo_move_to(cr,-3,-7);cairo_line_to(cr,-3,-3);
		cairo_move_to(cr,3,-7);cairo_line_to(cr,3,-3);
	} else if(kind==MODULE_TELEMETRY) {
		// A stepped load line.
		cairo_move_to(cr,-7,5);cairo_line_to(cr,-4,5);cairo_line_to(cr,-4,0);
		cairo_line_to(cr,0,0);cairo_line_to(cr,0,-5);cairo_line_to(cr,3,-5);
		cairo_line_to(cr,3,2);cairo_line_to(cr,7,2);
	} else if(kind==MODULE_SCREENSHOT) {
		for(int x=-1;x<=1;x+=2) for(int y=-1;y<=1;y+=2) {
			cairo_move_to(cr,3*x,6*y);
			cairo_line_to(cr,7*x,6*y);
			cairo_line_to(cr,7*x,2*y);
		}
	} else if(kind==MODULE_SETTINGS) {
		for(int i=-5;i<=5;i+=5) {
			int x=i?-2:2;
			cairo_move_to(cr,-7,i);cairo_line_to(cr,x-2,i);
			cairo_move_to(cr,x+2,i);cairo_line_to(cr,7,i);
			cairo_new_sub_path(cr);cairo_arc(cr,x,i,1.8,0,2*G_PI);
		}

	} else {
		cairo_move_to(cr,-7,0);cairo_line_to(cr,7,0);
		cairo_line_to(cr,2,-5);cairo_move_to(cr,7,0);cairo_line_to(cr,2,5);
	}
	cairo_stroke(cr);
}

static void refresh_entry(void) {
	filling=TRUE;
	gtk_editable_set_text(GTK_EDITABLE(entry),"");
	gtk_entry_grab_focus_without_selecting(GTK_ENTRY(entry));
	filling=FALSE;
	refresh();
}

static void complete(void) {
	if(chosen<0 || (guint)chosen>=results->len) return;
	struct suggestion *row=g_ptr_array_index(results,chosen);
	g_ptr_array_set_size(terms,0);
	g_clear_pointer(&last_chip,g_free);
	const char *space=strchr(row->path,' ');
	if(space) {
		g_ptr_array_add(terms,g_strndup(row->path,space-row->path));
		g_ptr_array_add(terms,g_strdup(space+1));
	} else {
		g_ptr_array_add(terms,g_strdup(row->path));
	}
	for(guint i=0;i<G_N_ELEMENTS(row->args) && row->args[i];i++)
		g_ptr_array_add(terms,g_strdup(row->args[i]));
	last_chip=g_strdup(row->chip);
	refresh_entry();
}

static void run_command(const char *path,const char *arg1,const char *arg2,gboolean confirmed) {
	node_request=++node_serial;
	gtk_editable_set_editable(GTK_EDITABLE(entry),FALSE);
	refresh();
	panelSlashRun((char *)path,(char *)arg1,(char *)arg2,node_request,confirmed);
}

static void activation(GtkEntry *input,gpointer data) {
	(void)input;(void)data;
	if(composing || node_request) return;
	if(confirm_command) {
		const struct slash_command *cmd=confirm_command;
		g_autofree char *arg=g_steal_pointer(&confirm_arg);
		confirm_command=NULL;
		run_command(cmd->path,arg,NULL,TRUE);
		return;
	}
	if(chosen<0 || (guint)chosen>=results->len) return;
	struct suggestion *row=g_ptr_array_index(results,chosen);
	if(!row->command || !row->ready || g_str_equal(row->path,"help")) {
		complete();
		return;
	}
	const struct slash_command *cmd=row->command;
	g_autofree char *arg1=g_strdup(row->args[0]);
	g_autofree char *arg2=g_strdup(row->args[1]);
	if(*cmd->confirmation) {
		complete();
		confirm_command=cmd;
		confirm_arg=g_steal_pointer(&arg1);
		refresh();
		return;
	}
	run_command(cmd->path,arg1,arg2,FALSE);
}

static void clicked(GtkButton *w,gpointer data) {
	(void)w;
	chosen=GPOINTER_TO_INT(data);
	complete();
}

static void show_help_description(void) {
	if(!showing_help || chosen<0) return;
	struct suggestion *row=g_ptr_array_index(results,chosen);
	gtk_label_set_text(GTK_LABEL(empty),row->command->description);
	gtk_widget_set_visible(empty,TRUE);
}

static void draw_rows(void) {
	GtkWidget *child;
	while((child=gtk_widget_get_first_child(list))) gtk_box_remove(GTK_BOX(list),child);
	for(guint i=0;i<results->len;i++) ((struct suggestion *)g_ptr_array_index(results,i))->item=NULL;
	for(int i=first;i<(int)results->len && i<first+limit;i++) {
		struct suggestion *s=g_ptr_array_index(results,i);
		GtkWidget *button=gtk_button_new();
		gtk_widget_add_css_class(button,"slash-row");
		gtk_widget_set_focusable(button,FALSE);
		gtk_widget_set_size_request(button,-1,ROW_HEIGHT);
		GtkWidget *line=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,12);
		gtk_widget_add_css_class(line,"slash-row-line");
		gtk_widget_set_can_target(line,FALSE);
		GtkWidget *icon;
		if(s->kind==RESULT_APP || (s->kind==RESULT_WINDOW && s->app)) {
			GIcon *art=g_app_info_get_icon(G_APP_INFO(s->app));
			GtkIconTheme *theme=gtk_icon_theme_get_for_display(gtk_widget_get_display(root));
			if(art && G_IS_THEMED_ICON(art) && gtk_icon_theme_has_gicon(theme,art))
				icon=gtk_image_new_from_gicon(art);
			else if(art && G_IS_FILE_ICON(art) && g_file_is_native(g_file_icon_get_file(G_FILE_ICON(art))))
				icon=gtk_image_new_from_gicon(art);
			else icon=gtk_image_new_from_icon_name("application-x-executable-symbolic");
			gtk_image_set_pixel_size(GTK_IMAGE(icon),20);
		} else {
			icon=gtk_drawing_area_new();
			gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(icon),glyph,GINT_TO_POINTER(s->kind),NULL);
		}
		gtk_widget_set_size_request(icon,24,24);
		gtk_widget_set_valign(icon,GTK_ALIGN_CENTER);
		gtk_box_append(GTK_BOX(line),icon);
		GtkWidget *name=gtk_label_new(s->name);
		gtk_label_set_single_line_mode(GTK_LABEL(name),TRUE);
		gtk_label_set_ellipsize(GTK_LABEL(name),PANGO_ELLIPSIZE_END);
		gtk_label_set_xalign(GTK_LABEL(name),0);
		gtk_widget_set_hexpand(name,TRUE);
		gtk_box_append(GTK_BOX(line),name);
		if(s->detail) {
			GtkWidget *detail=gtk_label_new(s->detail);
			gtk_widget_add_css_class(detail,"slash-row-detail");
			gtk_label_set_single_line_mode(GTK_LABEL(detail),TRUE);
			gtk_box_append(GTK_BOX(line),detail);
		}
		s->item=analog_item_new(line);
		analog_item_set_inherit_backdrop(s->item);
		analog_item_select(s->item,i==chosen);
		gtk_button_set_child(GTK_BUTTON(button),s->item);
		g_autofree char *accessible=s->detail?g_strdup_printf("%s, %s",s->name,s->detail):g_strdup(s->name);
		gtk_accessible_update_property(GTK_ACCESSIBLE(button),GTK_ACCESSIBLE_PROPERTY_LABEL,accessible,-1);
		if(s->command) gtk_accessible_update_property(GTK_ACCESSIBLE(button),
			GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,s->command->description,-1);
		gtk_accessible_update_state(GTK_ACCESSIBLE(button),GTK_ACCESSIBLE_STATE_SELECTED,i==chosen,-1);
		g_signal_connect(button,"clicked",G_CALLBACK(clicked),GINT_TO_POINTER(i));
		gtk_box_append(GTK_BOX(list),button);
	}
	show_help_description();
	notify_region();
}

static void draw_tail(void);
static void select_row(int delta) {
	if(!results->len) return;
	int next=CLAMP(chosen+delta,0,(int)results->len-1);
	if(next==chosen) return;
	int previous=chosen;chosen=next;
	show_help_description();
	draw_tail();
	if(chosen<first || chosen>=first+limit) {
		first=chosen<first?chosen:chosen-limit+1;draw_rows();return;
	}
	for(int i=first;i<(int)results->len && i<first+limit;i++) if(i==previous || i==chosen) {
		struct suggestion *s=g_ptr_array_index(results,i);
		analog_item_select(s->item,i==chosen);
		GtkWidget *button=gtk_widget_get_parent(s->item);
		gtk_accessible_update_state(GTK_ACCESSIBLE(button),GTK_ACCESSIBLE_STATE_SELECTED,i==chosen,-1);
	}
}
static gboolean scroll(GtkEventControllerScroll *controller,double dx,double dy,gpointer data) {
	(void)controller;(void)dx;(void)data;
	if(dy!=0) select_row(dy>0?1:-1);
	return dy!=0;
}

static PangoLayout *term_layout(GtkWidget *widget,const char *text) {
	PangoLayout *layout=gtk_widget_create_pango_layout(widget,text);
	PangoFontDescription *font=shell_font_description(NULL,13,PANGO_WEIGHT_SEMIBOLD);
	pango_layout_set_font_description(layout,font);pango_font_description_free(font);
	pango_layout_set_single_paragraph_mode(layout,TRUE);
	pango_layout_set_width(layout,(TERM_MAX-TERM_SEP)*PANGO_SCALE);
	pango_layout_set_ellipsize(layout,PANGO_ELLIPSIZE_END);
	return layout;
}
static const char *term_label(guint index) {
	return index+1==terms->len && last_chip?last_chip:g_ptr_array_index(terms,index);
}

static void term_draw(GtkDrawingArea *area,cairo_t *cr,int w,int h,gpointer data) {
	guint i=GPOINTER_TO_UINT(data);
	if(i>=terms->len) return;
	PangoLayout *layout=term_layout(GTK_WIDGET(area),term_label(i));
	const gboolean marked=i+1==terms->len && !*gtk_editable_get_text(GTK_EDITABLE(entry));
	slash_term_draw(cr,layout,w,h,TERM_SEP,i==0,marked);
	g_object_unref(layout);
}
static void draw_terms(void) {
	GtkWidget *child;
	while((child=gtk_widget_get_first_child(term_box))) gtk_box_remove(GTK_BOX(term_box),child);
	for(guint i=0;i<terms->len;i++) {
		const char *text=term_label(i);
		GtkWidget *chip=gtk_drawing_area_new();
		PangoLayout *layout=term_layout(chip,text);
		int w,h;pango_layout_get_pixel_size(layout,&w,&h);
		g_object_unref(layout);
		gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(chip),w+TERM_SEP);
		gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(chip),TERM_HEIGHT);
		gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(chip),term_draw,GUINT_TO_POINTER(i),NULL);
		gtk_widget_set_valign(chip,GTK_ALIGN_CENTER);
		gtk_widget_set_can_target(chip,FALSE);
		gtk_accessible_update_property(GTK_ACCESSIBLE(chip),GTK_ACCESSIBLE_PROPERTY_LABEL,text,-1);
		gtk_box_append(GTK_BOX(term_box),chip);
	}
	gtk_widget_set_visible(term_box,terms->len>0);
}

// Scope of the view the command runs in, and whether Enter runs it now.
static gboolean enter_runs(void) {
	if(node_request) return FALSE;
	if(confirm_command) return TRUE;
	if(chosen<0 || (guint)chosen>=results->len) return FALSE;
	const struct suggestion *row=g_ptr_array_index(results,chosen);
	return row->command && row->ready && !g_str_equal(row->path,"help");
}
static gboolean enter_live;
static void draw_tail(void) {
	g_autofree char *scope=g_utf8_strup(current_scope && *current_scope?current_scope:"Home",-1);
	gtk_label_set_text(GTK_LABEL(scope_label),scope);
	gboolean live=enter_runs();
	if(live!=enter_live) {enter_live=live;gtk_widget_queue_draw(enter_key);}
}
static void pocket_draw(GtkDrawingArea *area,cairo_t *cr,int w,int h,gpointer data) {
	(void)h;(void)data;
	PangoLayout *layout=gtk_widget_create_pango_layout(GTK_WIDGET(area),NULL);
	PangoFontDescription *font=shell_font_description(NULL,16,PANGO_WEIGHT_BOLD);
	pango_layout_set_font_description(layout,font);pango_font_description_free(font);
	slash_pocket_draw(cr,layout,w,POCKET_CUT);
	g_object_unref(layout);
}
static void enter_draw(GtkDrawingArea *area,cairo_t *cr,int w,int h,gpointer data) {
	(void)data;
	PangoLayout *layout=gtk_widget_create_pango_layout(GTK_WIDGET(area),NULL);
	PangoFontDescription *font=shell_font_description(NULL,10,PANGO_WEIGHT_SEMIBOLD);
	pango_layout_set_font_description(layout,font);pango_font_description_free(font);
	slash_enter_draw(cr,layout,w,h,enter_live);
	g_object_unref(layout);
}

// Build rows from command metadata and the live argument providers. GTK
// input, drawing and request lifetime stay outside the query model.
static const char *query_rows(const char *query) {
	const struct slash_command *exact=NULL;
	size_t length=0;
	for(guint i=0;i<commands->len;i++) {
		const struct slash_command *cmd=g_ptr_array_index(commands,i);
		size_t size=strlen(cmd->path);
		if(size>length && path_match(query,cmd->path)) {exact=cmd;length=size;}
	}
	if(exact && query[length] && g_str_equal(exact->path,"help")) {
		showing_help=TRUE;
		help_rows(query+length+1);
	} else if(exact && query[length] && exact->params[0]) {
		// Keep legacy /windows title search ahead of abbreviated
		// subcommands, which must be completed before they can act.
		gboolean window_search=g_str_equal(exact->path,"windows");
		if(!window_search) add_paths(query,FALSE);
		const char *hint=form_rows(exact,query+length+1);
		if(window_search) add_paths(query,TRUE);
		return hint;
	} else {
		if(exact && query[length] && !query[length+1])
			add_row(command_glyph(exact->path),exact->path,exact->path,exact,NULL,NULL,TRUE);
		add_paths(query,FALSE);
	}
	return "No matching command.";
}

static void refresh_typed(const char *typed) {
	GString *line=g_string_new(NULL);
	for(guint i=0;i<terms->len;i++) g_string_append_printf(line,"%s ",(const char *)g_ptr_array_index(terms,i));
	g_string_append(line,typed);
	g_autofree char *copy=g_string_free(line,FALSE);
	char *query=g_strchug(copy);
	if(*query=='/') query=g_strchug(query+1);
	// Accept pasted whitespace between terms without changing chip layout.
	char *out=query;
	for(const char *p=query;*p;p++) {
		char ch=g_ascii_isspace(*p)?' ':*p;
		if(ch==' ' && out>query && out[-1]==' ') continue;
		*out++=ch;
	}
	*out=0;
	g_ptr_array_set_size(results,0);
	chosen=0;first=0;showing_help=FALSE;
	const char *hint="No matching command.";
	g_autofree char *prompt=NULL;
	if(node_request) {
		hint="Applying…";
	} else if(command_message) {
		hint=command_message;
	} else if(confirm_command) {
		prompt=g_strdup_printf(confirm_command->confirmation,confirm_arg);
		hint=prompt;
	} else {
		hint=query_rows(query);
	}
	if(results->len==0) chosen=-1;
	if(chosen>=limit) first=chosen-limit+1;
	gtk_label_set_text(GTK_LABEL(empty),hint);
	gtk_widget_set_visible(empty,results->len==0);
	draw_terms();
	draw_rows();
	draw_tail();
}

static void refresh(void) {
	refresh_typed(gtk_editable_get_text(GTK_EDITABLE(entry)));
}
// An exact list term followed by a space becomes a chip, as if chosen.
static gboolean promote_typed_term(void) {
	const char *text=gtk_editable_get_text(GTK_EDITABLE(entry));
	size_t length=strlen(text);
	if(!length || text[length-1]!=' ') return FALSE;
	g_autofree char *typed=g_strndup(text,length-1);
	const char *start=typed+strspn(typed," ");
	if(!terms->len && *start=='/') start+=1+strspn(start+1," ");
	if(!*start || g_ascii_isspace(start[strlen(start)-1])) return FALSE;
	refresh_typed(typed);
	g_autofree char *term=g_utf8_casefold(start,-1);
	for(guint i=0;i<results->len;i++) {
		g_autofree char *name=g_utf8_casefold(((struct suggestion *)g_ptr_array_index(results,i))->name,-1);
		if(!g_str_equal(name,term)) continue;
		chosen=(int)i;
		complete();
		return TRUE;
	}
	return FALSE;
}
static void forget_edit_state(void) {
	confirm_command=NULL;
	g_clear_pointer(&confirm_arg,g_free);
	g_clear_pointer(&command_message,g_free);
}
static void edited(GtkEditable *editable,gpointer data) {
	(void)editable;(void)data;
	if(filling || !unfold.target) return;
	forget_edit_state();
	if(!promote_typed_term()) refresh();
}
// Backspace with no typed text removes only the last chosen term.
static gboolean remove_last_term(void) {
	if(!terms->len || *gtk_editable_get_text(GTK_EDITABLE(entry)) ||
		!gtk_editable_get_editable(GTK_EDITABLE(entry))) return FALSE;
	g_ptr_array_set_size(terms,terms->len-1);
	g_clear_pointer(&last_chip,g_free);
	forget_edit_state();
	refresh();
	return TRUE;
}
static void preedit(GtkText *text,const char *value,gpointer data) {
	(void)text;(void)data;composing=value && *value;
}
static gboolean keyboard(GtkEventControllerKey *keys,guint key,guint code,GdkModifierType mods,gpointer data) {
	(void)keys;(void)code;(void)data;
	if(mods&(GDK_SHIFT_MASK|GDK_CONTROL_MASK|GDK_ALT_MASK|GDK_SUPER_MASK|GDK_META_MASK|GDK_HYPER_MASK)) return FALSE;
	if(key==GDK_KEY_Return || key==GDK_KEY_KP_Enter) {
		// Let GTK/IME handle the first press. A repeat must never run a
		// command at the next stage after the same press selected a module.
		if(enter_held && !composing) return TRUE;
		enter_held=TRUE;
		return FALSE;
	}
	if(composing) return FALSE;
	switch(key) {
	case GDK_KEY_Tab:
		if(!tab_held) {tab_held=TRUE;complete();}
		return TRUE;
	case GDK_KEY_Down: select_row(1);return TRUE;
	case GDK_KEY_Up: select_row(-1);return TRUE;
	case GDK_KEY_BackSpace: return remove_last_term();
	default: return FALSE;
	}
}
static void release(GtkEventControllerKey *keys,guint key,guint code,GdkModifierType mods,gpointer data) {
	(void)keys;(void)code;(void)mods;(void)data;
	if(key==GDK_KEY_Tab || key==GDK_KEY_ISO_Left_Tab) tab_held=FALSE;
	if(key==GDK_KEY_Return || key==GDK_KEY_KP_Enter) enter_held=FALSE;
}
// Each pane asks the WM for live glass over the windows behind it. Without
// the slot the pane keeps a translucent tint and never resamples the wallpaper.
static GtkWidget *pane(GtkWidget *content,int slot) {
	GtkWidget *w=gtk_overlay_new(),*glass=analog_glass_new();
	analog_glass_set_scene_backdrop(glass,slot);
	gtk_overlay_set_child(GTK_OVERLAY(w),glass);
	gtk_overlay_add_overlay(GTK_OVERLAY(w),content);
	gtk_overlay_set_measure_overlay(GTK_OVERLAY(w),content,TRUE);
	gtk_widget_set_hexpand(w,TRUE);
	return w;
}
static void guide_draw(GtkDrawingArea *area,cairo_t *cr,int w,int h,gpointer data) {
	(void)area;(void)h;(void)data;slash_guide_draw(cr,w);
}

GtkWidget *slash_ui_new(void (*close)(void),void (*layout_changed)(void)) {
	close_slash=close;notify_region=layout_changed;
	results=g_ptr_array_new_with_free_func(suggestion_free);
	terms=g_ptr_array_new_with_free_func(g_free);
	commands=g_ptr_array_new_with_free_func(command_free);
	root=g_object_new(SLASH_TYPE_BOX,"orientation",GTK_ORIENTATION_VERTICAL,NULL);
	gtk_widget_set_halign(root,GTK_ALIGN_CENTER);
	gtk_widget_set_valign(root,GTK_ALIGN_END);
	GtkWidget *body=gtk_box_new(GTK_ORIENTATION_VERTICAL,10);
	gtk_widget_add_css_class(body,"slash-suggestions");
	list=gtk_box_new(GTK_ORIENTATION_VERTICAL,6);
	gtk_box_append(GTK_BOX(body),list);
	empty=gtk_label_new("");
	gtk_widget_add_css_class(empty,"slash-empty");
	gtk_label_set_wrap(GTK_LABEL(empty),TRUE);
	gtk_label_set_max_width_chars(GTK_LABEL(empty),40);
	gtk_label_set_wrap_mode(GTK_LABEL(empty),PANGO_WRAP_WORD_CHAR);
	gtk_label_set_xalign(GTK_LABEL(empty),0);
	gtk_box_append(GTK_BOX(body),empty);
	GtkWidget *guide=gtk_drawing_area_new();
	gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(guide),19);
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(guide),guide_draw,NULL,NULL);
	gtk_widget_set_can_target(guide,FALSE);
	gtk_box_append(GTK_BOX(body),guide);
	gtk_box_append(GTK_BOX(root),pane(body,SCENE_GLASS_SLASH));
	GtkEventController *wheel=gtk_event_controller_scroll_new(GTK_EVENT_CONTROLLER_SCROLL_VERTICAL|GTK_EVENT_CONTROLLER_SCROLL_DISCRETE);
	g_signal_connect(wheel,"scroll",G_CALLBACK(scroll),NULL);
	gtk_widget_add_controller(body,wheel);
	GtkWidget *prompt=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8);
	gtk_widget_add_css_class(prompt,"home-slash");
	gtk_widget_add_css_class(prompt,"slash-prompt");
	GtkWidget *pocket=gtk_drawing_area_new();
	gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(pocket),POCKET_SIZE);
	gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(pocket),POCKET_SIZE);
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(pocket),pocket_draw,NULL,NULL);
	gtk_widget_set_valign(pocket,GTK_ALIGN_CENTER);
	gtk_widget_set_can_target(pocket,FALSE);
	gtk_accessible_update_property(GTK_ACCESSIBLE(pocket),GTK_ACCESSIBLE_PROPERTY_LABEL,"Slash",-1);
	gtk_box_append(GTK_BOX(prompt),pocket);
	term_box=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,4);
	gtk_widget_set_visible(term_box,FALSE);
	gtk_box_append(GTK_BOX(prompt),term_box);
	entry=gtk_entry_new();
	gtk_entry_set_max_length(GTK_ENTRY(entry),160);
	gtk_editable_set_width_chars(GTK_EDITABLE(entry),1);
	gtk_editable_set_max_width_chars(GTK_EDITABLE(entry),1);
	gtk_widget_set_hexpand(entry,TRUE);
	gtk_accessible_update_property(GTK_ACCESSIBLE(entry),GTK_ACCESSIBLE_PROPERTY_LABEL,"Slash command",
		GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,"Use Up and Down to select, Tab to complete, Backspace in an empty field to remove the last term, Enter to run, or Escape to close.",-1);
	gtk_box_append(GTK_BOX(prompt),entry);
	GtkWidget *tail=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8);
	gtk_widget_add_css_class(tail,"slash-tail");
	gtk_widget_set_valign(tail,GTK_ALIGN_CENTER);
	scope_label=gtk_label_new("HOME");
	gtk_widget_add_css_class(scope_label,"slash-scope");
	gtk_box_append(GTK_BOX(tail),scope_label);
	enter_key=gtk_drawing_area_new();
	gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(enter_key),ENTER_WIDTH);
	gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(enter_key),ENTER_HEIGHT);
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(enter_key),enter_draw,NULL,NULL);
	gtk_widget_set_valign(enter_key,GTK_ALIGN_CENTER);
	gtk_widget_set_can_target(enter_key,FALSE);
	gtk_box_append(GTK_BOX(tail),enter_key);
	gtk_box_append(GTK_BOX(prompt),tail);
	gtk_box_append(GTK_BOX(root),pane(prompt,SCENE_GLASS_SLASH_PROMPT));
	GtkEventController *keys=gtk_event_controller_key_new();
	gtk_event_controller_set_propagation_phase(keys,GTK_PHASE_CAPTURE);
	g_signal_connect(keys,"key-pressed",G_CALLBACK(keyboard),NULL);
	g_signal_connect(keys,"key-released",G_CALLBACK(release),NULL);
	gtk_widget_add_controller(entry,keys);
	GtkEditable *delegate=gtk_editable_get_delegate(GTK_EDITABLE(entry));
	if(GTK_IS_TEXT(delegate)) g_signal_connect(delegate,"preedit-changed",G_CALLBACK(preedit),NULL);
	g_signal_connect(entry,"changed",G_CALLBACK(edited),NULL);
	g_signal_connect(entry,"activate",G_CALLBACK(activation),NULL);
	gtk_widget_set_visible(root,FALSE);
	return root;
}

static gboolean slash_animations(void) {
	gboolean enabled=TRUE;
	g_object_get(gtk_widget_get_settings(root),"gtk-enable-animations",&enabled,NULL);
	return enabled;
}
static gboolean unfold_frame(GtkWidget *widget,GdkFrameClock *clock,gpointer data) {
	(void)data;
	overlay_unfold_advance(&unfold,gdk_frame_clock_get_frame_time(clock),slash_animations());
	gtk_widget_queue_draw(widget);
	if(unfold.progress!=unfold.target) return G_SOURCE_CONTINUE;
	unfold_tick=0;
	if(!unfold.target) gtk_widget_set_visible(widget,FALSE);
	return G_SOURCE_REMOVE;
}
static void animate_slash(gboolean open,gboolean enabled) {
	if(unfold_tick) gtk_widget_remove_tick_callback(root,unfold_tick);
	unfold_tick=0;
	overlay_unfold_start(&unfold,open);
	if(enabled && unfold.progress!=unfold.target) {
		unfold_tick=gtk_widget_add_tick_callback(root,unfold_frame,NULL,NULL);
	} else {
		unfold.progress=unfold.target;
		if(!open) gtk_widget_set_visible(root,FALSE);
	}
	gtk_widget_queue_draw(root);
}
void slash_ui_show(void) {
	load_commands();
	g_clear_pointer(&catalog,g_ptr_array_unref);
	catalog=app_catalog_snapshot();
	windows_reset();
	g_ptr_array_set_size(terms,0);
	g_clear_pointer(&last_chip,g_free);
	composing=tab_held=enter_held=FALSE;
	gtk_widget_set_can_target(root,TRUE);
	gtk_widget_set_can_focus(root,TRUE);
	gtk_widget_set_visible(root,TRUE);
	animate_slash(TRUE,slash_animations());
	refresh_entry();
}
// Open with terms already chosen, as if the person had completed them.
void slash_ui_show_terms(const char *preset) {
	slash_ui_show();
	if(!preset || !*preset) return;
	g_auto(GStrv) words=g_strsplit(preset," ",-1);
	for(guint i=0;words[i];i++) if(*words[i]) g_ptr_array_add(terms,g_strdup(words[i]));
	refresh_entry();
}
void slash_ui_hide(void) {
	// Release input while the projection is still on screen.
	animate_slash(FALSE,gtk_widget_get_mapped(root) && slash_animations());
	gtk_widget_set_can_target(root,FALSE);
	gtk_widget_set_can_focus(root,FALSE);
	composing=tab_held=enter_held=FALSE;
	windows_reset();
	forget_edit_state();
	node_request=0;
	gtk_editable_set_editable(GTK_EDITABLE(entry),TRUE);
}
void slash_ui_finish_close(void) {
	if(root && !unfold.target && unfold_tick) animate_slash(FALSE,FALSE);
}
struct node_result { guint64 request; char *message; };
static void free_node_result(gpointer data) {
	struct node_result *result=data;
	g_free(result->message);
	g_free(result);
}
static gboolean show_command_message(gpointer data) {
	struct node_result *result=data;
	if(result->request!=node_request || !unfold.target) return G_SOURCE_REMOVE;
	node_request=0;
	command_message=g_strdup(result->message);
	gtk_editable_set_editable(GTK_EDITABLE(entry),TRUE);
	refresh();
	return G_SOURCE_REMOVE;
}
void slash_ui_command_message(guint64 request,const char *message) {
	struct node_result *result=g_new(struct node_result,1);
	*result=(struct node_result){request,g_strdup(message)};
	g_idle_add_full(G_PRIORITY_DEFAULT,show_command_message,result,free_node_result);
}
static gboolean finish_command(gpointer data) {
	guint64 request=GPOINTER_TO_SIZE(data);
	// The acknowledged selection may already have closed Slash.
	if(request!=node_request || !unfold.target) return G_SOURCE_REMOVE;
	node_request=0;
	gtk_editable_set_editable(GTK_EDITABLE(entry),TRUE);
	close_slash();
	return G_SOURCE_REMOVE;
}
void slash_ui_command_done(guint64 request) {
	g_idle_add(finish_command,GSIZE_TO_POINTER(request));
}
static char *row_field(const char *text) {
	// Tabs and line breaks separate rows on the way to the Shell service.
	char *copy=g_strdup(text?text:"");
	for(char *c=copy;*c;c++) if(*c=='\t' || *c=='\n' || *c=='\r') *c=' ';
	return copy;
}
void slash_ui_window_row(guint32 serial,guint64 id,const char *title,const char *app_id) {
	if(!window_waiting || serial!=window_waiting || !id) return;
	g_autofree char *t=row_field(title),*a=row_field(app_id);
	g_string_append_printf(window_buffer,"%" G_GUINT64_FORMAT "\t%s\t%s\n",id,t,a);
}
void slash_ui_window_end(guint32 serial) {
	if(!window_waiting || serial!=window_waiting) return;
	window_waiting=0;
	char *joined=panelSlashWindowRows(window_buffer->str,TRUE);
	g_string_truncate(window_buffer,0);
	window_rows=g_ptr_array_new_with_free_func(window_row_free);
	g_auto(GStrv) lines=g_strsplit(joined?joined:"","\n",-1);
	free(joined);
	for(int i=0;lines[i];i++) {
		g_auto(GStrv) f=g_strsplit(lines[i],"\t",5);
		if(g_strv_length(f)!=5) continue;
		struct window_row *w=g_new0(struct window_row,1);
		w->id=g_ascii_strtoull(f[0],NULL,10);
		w->node=g_strdup(f[1]);
		w->key=atoi(f[2]);
		w->title=g_strdup(f[3]);
		w->app=g_strdup(f[4]);
		w->info=catalog_app(w->app);
		g_ptr_array_add(window_rows,w);
	}
	if(unfold.target) refresh();
}
gboolean slash_ui_composing(void) {return composing;}
void slash_ui_fit(int width,int height) {
	gtk_widget_set_size_request(root,MIN(WIDTH_CAP,MAX(1,width-24)),-1);
	gtk_widget_set_margin_bottom(root,panel_gap()+HOME_HEIGHT+9);
	int next=CLAMP((height-panel_gap()-HOME_HEIGHT-140)/(ROW_HEIGHT+6),1,ROW_COUNT);
	if(next!=limit) {
		limit=next;
		if(unfold.target) {
			first=MAX(0,chosen-limit+1);
			draw_rows();
		}
	}
}
void slash_ui_nodes(const char *list_text) {
	// A changed catalog invalidates any unsubmitted confirmation.
	confirm_command=NULL;
	g_clear_pointer(&confirm_arg,g_free);
	g_clear_pointer(&node_names,g_strfreev);
	node_names=g_strsplit(list_text?list_text:"","\n",-1);
	windows_reset();
	if(unfold.target) refresh();
}
