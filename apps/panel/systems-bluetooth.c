//go:build linux && cgo && panel

#include "systems-bluetooth.h"
#include <stdlib.h>
#include <string.h>

#define BLUEZ "org.bluez"
#define ADAPTER "org.bluez.Adapter1"
#define DEVICE "org.bluez.Device1"
#define AGENT_PATH "/org/mothership/systems/agent"
extern void panelHomeNotice(char *,char *);
enum { SCAN_SECONDS=30, PROMPT_SECONDS=30, CONNECT_TIMEOUT=30000, PAIR_TIMEOUT=60000 };

static GDBusObjectManager *manager;
// Pairing belongs to the board. Discovery and paired-device actions can
// continue on the shared watch after the board closes.
static GCancellable *cancel,*watch_cancel;
static void (*on_changed)(void),(*on_watch)(void);
static gboolean active,watching,powering,discovering;
static char *adapter_path,*adapter_label,*scan_adapter;
static enum bt_state state=BT_LOADING;
static GPtrArray *paired_list,*nearby_list,*unnamed_list;
static int unnamed_count;
static GHashTable *busy,*errors,*seen,*settling;
// Connected flag of each paired device at the last change, for notices.
static GHashTable *linked;
static guint scan_timer,changed_timer,prompt_timer,agent_id;
static gint64 scan_end;
static struct bt_pairing pairing;
static GDBusMethodInvocation *prompt_call;
static void settle_device_actions(void);

static void device_free(gpointer p) {
	struct bt_device *d=p;
	g_free(d->path);g_free(d->name);g_free(d->icon);g_free(d->status);g_free(d->error);g_free(d);
}
static GDBusConnection *bus(void) {
	return manager?g_dbus_object_manager_client_get_connection(G_DBUS_OBJECT_MANAGER_CLIENT(manager)):NULL;
}
static GVariant *cached(GDBusInterface *i,const char *name) {
	return i?g_dbus_proxy_get_cached_property(G_DBUS_PROXY(i),name):NULL;
}
static char *prop_text(GDBusInterface *i,const char *name) {
	g_autoptr(GVariant) v=cached(i,name);
	return v && (g_variant_is_of_type(v,G_VARIANT_TYPE_STRING) || g_variant_is_of_type(v,G_VARIANT_TYPE_OBJECT_PATH))?
		g_variant_dup_string(v,NULL):NULL;
}
static gboolean prop_flag(GDBusInterface *i,const char *name) {
	g_autoptr(GVariant) v=cached(i,name);
	return v && g_variant_is_of_type(v,G_VARIANT_TYPE_BOOLEAN) && g_variant_get_boolean(v);
}

// A soft or hard rfkill block keeps BlueZ from powering the adapter.
static gboolean rfkill_blocked(void) {
	GDir *dir=g_dir_open("/sys/class/rfkill",0,NULL);
	if(!dir) return FALSE;
	gboolean blocked=FALSE;
	for(const char *n;(n=g_dir_read_name(dir));) {
		g_autofree char *type_path=g_build_filename("/sys/class/rfkill",n,"type",NULL),*type=NULL;
		if(!g_file_get_contents(type_path,&type,NULL,NULL) || !g_str_has_prefix(type,"bluetooth")) continue;
		for(int k=0;k<2;k++) {
			g_autofree char *p=g_build_filename("/sys/class/rfkill",n,k?"hard":"soft",NULL),*v=NULL;
			if(g_file_get_contents(p,&v,NULL,NULL) && atoi(v)==1) blocked=TRUE;
		}
	}
	g_dir_close(dir);
	return blocked;
}

static int by_paired(gconstpointer a,gconstpointer b) {
	const struct bt_device *x=*(struct bt_device **)a,*y=*(struct bt_device **)b;
	if(x->connected!=y->connected) return x->connected?-1:1;
	return g_utf8_collate(x->name,y->name);
}
static int by_signal(gconstpointer a,gconstpointer b) {
	const struct bt_device *x=*(struct bt_device **)a,*y=*(struct bt_device **)b;
	return (y->has_rssi?y->rssi:-127)-(x->has_rssi?x->rssi:-127);
}

static void rebuild(void) {
	if(!paired_list) {
		paired_list=g_ptr_array_new_with_free_func(device_free);
		nearby_list=g_ptr_array_new_with_free_func(device_free);
		unnamed_list=g_ptr_array_new_with_free_func(device_free);
	}
	g_ptr_array_set_size(paired_list,0);
	g_ptr_array_set_size(nearby_list,0);
	g_ptr_array_set_size(unnamed_list,0);
	unnamed_count=0;
	g_clear_pointer(&adapter_path,g_free);
	g_clear_pointer(&adapter_label,g_free);
	if(!manager) return;
	g_autofree char *owner=g_dbus_object_manager_client_get_name_owner(G_DBUS_OBJECT_MANAGER_CLIENT(manager));
	if(!owner) {state=BT_NO_ADAPTER;return;}
	GList *objects=g_dbus_object_manager_get_objects(manager);
	gboolean powered=FALSE;
	g_autofree char *power_state=NULL;
	for(GList *l=objects;l && !adapter_path;l=l->next) {
		g_autoptr(GDBusInterface) a=g_dbus_object_get_interface(l->data,ADAPTER);
		if(!a) continue;
		adapter_path=g_strdup(g_dbus_object_get_object_path(l->data));
		adapter_label=prop_text(a,"Alias");
		if(!adapter_label) adapter_label=prop_text(a,"Name");
		powered=prop_flag(a,"Powered");
		discovering=prop_flag(a,"Discovering");
		power_state=prop_text(a,"PowerState");
	}
	if(!adapter_path) state=BT_NO_ADAPTER;
	else if(g_strcmp0(power_state,"off-blocked")==0 || (!powered && rfkill_blocked())) state=BT_BLOCKED;
	else state=powered?BT_ON:BT_OFF;
	for(GList *l=objects;l && adapter_path;l=l->next) {
		g_autoptr(GDBusInterface) i=g_dbus_object_get_interface(l->data,DEVICE);
		if(!i) continue;
		g_autofree char *owner_adapter=prop_text(i,"Adapter");
		if(g_strcmp0(owner_adapter,adapter_path)!=0) continue;
		struct bt_device *d=g_new0(struct bt_device,1);
		d->path=g_strdup(g_dbus_object_get_object_path(l->data));
		g_autofree char *real=prop_text(i,"Name");
		d->named=real!=NULL;
		d->name=prop_text(i,"Alias");
		if(!d->name) d->name=prop_text(i,"Address");
		if(!d->name) d->name=g_strdup("Device");
		d->icon=prop_text(i,"Icon");
		d->paired=prop_flag(i,"Paired");
		d->connected=prop_flag(i,"Connected");
		g_autoptr(GVariant) rssi=cached(i,"RSSI");
		d->has_rssi=rssi && g_variant_is_of_type(rssi,G_VARIANT_TYPE_INT16);
		d->rssi=d->has_rssi?g_variant_get_int16(rssi):-127;
		d->battery=-1;
		g_autoptr(GDBusInterface) b=g_dbus_object_get_interface(l->data,"org.bluez.Battery1");
		g_autoptr(GVariant) level=cached(b,"Percentage");
		if(level && g_variant_is_of_type(level,G_VARIANT_TYPE_BYTE)) d->battery=g_variant_get_byte(level);
		const char *work=g_hash_table_lookup(busy,d->path);
		d->busy=work!=NULL;
		d->error=g_strdup(g_hash_table_lookup(errors,d->path));
		d->status=work?g_strdup(work):d->connected?(d->battery>=0?g_strdup_printf("Connected · %d%%",d->battery):
			g_strdup("Connected")):g_strdup(d->paired?"Not connected":"");
		if(d->paired) {g_ptr_array_add(paired_list,d);continue;}
		if(d->has_rssi && scan_adapter) g_hash_table_add(seen,g_strdup(d->path));
		if(!d->has_rssi && !g_hash_table_contains(seen,d->path)) {device_free(d);continue;}
		if(d->named) g_ptr_array_add(nearby_list,d);
		else {unnamed_count++;g_ptr_array_add(unnamed_list,d);}
	}
	g_ptr_array_sort(paired_list,by_paired);
	g_ptr_array_sort(nearby_list,by_signal);
	g_ptr_array_sort(unnamed_list,by_signal);
	g_list_free_full(objects,g_object_unref);
}

static void notice(const char *title,const char *body) {
	char *t=g_strdup(title),*b=g_strdup(body);
	panelHomeNotice(t,b);
	g_free(t);g_free(b);
}
// One notice when a paired device connects or disconnects while the adapter
// stays on. The first report, power changes and a lost bluetoothd only
// reset the baseline; a newly paired device that connects counts.
static void announce_links(void) {
	if(state!=BT_ON) {g_clear_pointer(&linked,g_hash_table_unref);return;}
	GHashTable *now=g_hash_table_new_full(g_str_hash,g_str_equal,g_free,NULL);
	for(guint i=0;i<paired_list->len;i++) {
		const struct bt_device *d=g_ptr_array_index(paired_list,i);
		g_hash_table_insert(now,g_strdup(d->path),GINT_TO_POINTER(d->connected));
		if(!linked || d->connected==GPOINTER_TO_INT(g_hash_table_lookup(linked,d->path))) continue;
		g_autofree char *body=d->connected && d->battery>=0?g_strdup_printf("%s · %d%%",d->name,d->battery):g_strdup(d->name);
		notice(d->connected?"Bluetooth connected":"Bluetooth disconnected",body);
	}
	if(linked) g_hash_table_unref(linked);
	linked=now;
}

static gboolean emit_changed(gpointer unused) {
	(void)unused;
	changed_timer=0;
	settle_device_actions();
	rebuild();
	announce_links();
	if(scan_adapter && (state!=BT_ON || g_strcmp0(scan_adapter,adapter_path)!=0)) bt_scan(FALSE);
	if(active && on_changed) on_changed();
	if(watching && on_watch) on_watch();
	return G_SOURCE_REMOVE;
}
// Discovery sends bursts of property changes; coalesce them.
static void changed_soon(void) {
	if(!changed_timer) changed_timer=g_timeout_add(60,emit_changed,NULL);
}
static void any_signal(void) {changed_soon();}

static char *error_text(const char *verb,GError *e) {
	g_autofree char *remote=g_dbus_error_get_remote_error(e);
	g_dbus_error_strip_remote_error(e);
	const char *m=e->message,*why=m;
	if(strstr(m,"page-timeout") || strstr(m,"Page Timeout") || strstr(m,"Host is down") ||
		strstr(m,"not available") || strstr(m,"profile-unavailable")) why="device not reachable";
	else if(remote && g_str_has_suffix(remote,"AuthenticationRejected")) why="rejected on the device";
	else if(remote && g_str_has_suffix(remote,"AuthenticationCanceled")) why="cancelled";
	else if(remote && g_str_has_suffix(remote,"AuthenticationFailed")) why="authentication failed";
	else if(remote && g_str_has_suffix(remote,"NoReply")) why="no response";
	else if(g_error_matches(e,G_IO_ERROR,G_IO_ERROR_TIMED_OUT)) why="no response";
	return g_strdup_printf("Could not %s: %s",verb,why);
}
static gboolean cancelled(GError *e) {return g_error_matches(e,G_IO_ERROR,G_IO_ERROR_CANCELLED);}

static void call(const char *path,const char *iface,const char *method,GVariant *params,int timeout,
		GAsyncReadyCallback done,gpointer data) {
	GDBusConnection *c=bus();
	if(!c) {
		if(params) g_variant_unref(g_variant_ref_sink(params));
		if(data) g_free(data);
		return;
	}
	g_dbus_connection_call(c,BLUEZ,path,iface,method,params,NULL,G_DBUS_CALL_FLAGS_NO_AUTO_START,timeout,
		done?cancel:NULL,done,data);
}
static void set_property(const char *path,const char *iface,const char *name,GVariant *value,
		GAsyncReadyCallback done,gpointer data) {
	GDBusConnection *c=bus();
	if(!c) {g_variant_unref(g_variant_ref_sink(value));g_free(data);return;}
	g_dbus_connection_call(c,BLUEZ,path,"org.freedesktop.DBus.Properties","Set",
		g_variant_new("(ssv)",iface,name,value),NULL,G_DBUS_CALL_FLAGS_NO_AUTO_START,5000,cancel,done,data);
}

enum device_action { CONNECT, DISCONNECT, FORGET };
struct request { char *path; enum device_action action; guint timeout; };
static const char *action_verb[]={"connect","disconnect","forget"};
static const char *action_status[]={"Connecting…","Disconnecting…","Forgetting…"};

static void request_free(gpointer data) {
	struct request *r=data;
	g_clear_handle_id(&r->timeout,g_source_remove);
	g_free(r->path);
	g_free(r);
}

static gboolean request_settled(const struct request *r) {
	if(!manager) return TRUE;
	g_autoptr(GDBusInterface) device=g_dbus_object_manager_get_interface(manager,r->path,DEVICE);
	if(!device) return TRUE;
	if(r->action==FORGET) return !prop_flag(device,"Paired");
	return prop_flag(device,"Connected")== (r->action==CONNECT);
}

static void settle_device_actions(void) {
	if(!settling) return;
	GHashTableIter iter;
	gpointer value;
	g_hash_table_iter_init(&iter,settling);
	while(g_hash_table_iter_next(&iter,NULL,&value)) {
		struct request *r=value;
		if(!request_settled(r)) continue;
		g_hash_table_remove(busy,r->path);
		g_hash_table_iter_remove(&iter);
	}
}

static gboolean request_unconfirmed(gpointer data) {
	struct request *r=data;
	r->timeout=0;
	if(!request_settled(r)) {
		g_hash_table_replace(errors,g_strdup(r->path),
			g_strdup_printf("Could not %s: Bluetooth did not report the change",action_verb[r->action]));
	}
	g_hash_table_remove(busy,r->path);
	g_hash_table_remove(settling,r->path);
	changed_soon();
	return G_SOURCE_REMOVE;
}

static void request_done(GObject *source,GAsyncResult *result,gpointer data) {
	struct request *r=data;
	g_autoptr(GError) e=NULL;
	g_autoptr(GVariant) reply=g_dbus_connection_call_finish(G_DBUS_CONNECTION(source),result,&e);
	if(e && cancelled(e)) {request_free(r);return;}
	if(!e && !request_settled(r)) {
		r->timeout=g_timeout_add(3000,request_unconfirmed,r);
		g_hash_table_insert(settling,r->path,r);
	} else {
		g_hash_table_remove(busy,r->path);
		if(e) g_hash_table_replace(errors,g_strdup(r->path),error_text(action_verb[r->action],e));
		request_free(r);
	}
	changed_soon();
}

static void device_request(const char *path,enum device_action action) {
	GDBusConnection *c=bus();
	if(!path || !c || state!=BT_ON || g_hash_table_contains(busy,path)) return;
	if(action==FORGET && !adapter_path) return;
	g_hash_table_remove(errors,path);
	g_hash_table_replace(busy,g_strdup(path),g_strdup(action_status[action]));
	struct request *r=g_new0(struct request,1);
	*r=(struct request){.path=g_strdup(path),.action=action};
	if(action==FORGET) {
		g_dbus_connection_call(c,BLUEZ,adapter_path,ADAPTER,"RemoveDevice",g_variant_new("(o)",path),
			NULL,G_DBUS_CALL_FLAGS_NO_AUTO_START,5000,watch_cancel,request_done,r);
	} else {
		g_dbus_connection_call(c,BLUEZ,path,DEVICE,action==CONNECT?"Connect":"Disconnect",NULL,
			NULL,G_DBUS_CALL_FLAGS_NO_AUTO_START,CONNECT_TIMEOUT,watch_cancel,request_done,r);
	}
	changed_soon();
}

void bt_connect(const char *path,gboolean on) {
	device_request(path,on?CONNECT:DISCONNECT);
}

static void power_done(GObject *source,GAsyncResult *result,gpointer data) {
	g_autoptr(GError) e=NULL;
	g_autoptr(GVariant) reply=g_dbus_connection_call_finish(G_DBUS_CONNECTION(source),result,&e);
	gboolean on=GPOINTER_TO_INT(data);
	if(e && cancelled(e)) return;
	powering=FALSE;
	if(e && adapter_path) g_hash_table_replace(errors,g_strdup(adapter_path),error_text(on?"turn Bluetooth on":"turn Bluetooth off",e));
	else if(adapter_path) g_hash_table_remove(errors,adapter_path);
	changed_soon();
}
gboolean bt_set_power(gboolean on) {
	if(!adapter_path || powering || state==BT_BLOCKED) return FALSE;
	GDBusConnection *c=bus();
	if(!c) return FALSE;
	if(!on) bt_scan(FALSE);
	powering=TRUE;
	g_dbus_connection_call(c,BLUEZ,adapter_path,"org.freedesktop.DBus.Properties","Set",
		g_variant_new("(ssv)",ADAPTER,"Powered",g_variant_new_boolean(on)),NULL,G_DBUS_CALL_FLAGS_NO_AUTO_START,
		5000,cancel,power_done,GINT_TO_POINTER(on));
	changed_soon();
	return TRUE;
}

static gboolean scan_expired(gpointer unused) {(void)unused;scan_timer=0;bt_scan(FALSE);return G_SOURCE_REMOVE;}
static void scan_done(GObject *source,GAsyncResult *result,gpointer data) {
	g_autoptr(GError) e=NULL;
	g_autoptr(GVariant) reply=g_dbus_connection_call_finish(G_DBUS_CONNECTION(source),result,&e);
	// A reply can arrive after Stop or after the next scan starts.
	if(!e || GPOINTER_TO_UINT(data)!=scan_timer) return;
	g_hash_table_replace(errors,g_strdup(scan_adapter),error_text("scan",e));
	bt_scan(FALSE);
}
void bt_scan(gboolean on) {
	if(!on) {
		if(!scan_adapter) return;
		call(scan_adapter,ADAPTER,"StopDiscovery",NULL,5000,NULL,NULL);
		g_clear_pointer(&scan_adapter,g_free);
		g_clear_handle_id(&scan_timer,g_source_remove);
		changed_soon();
		return;
	}
	GDBusConnection *c=bus();
	if(!c || !adapter_path || scan_adapter || state!=BT_ON) return;
	scan_adapter=g_strdup(adapter_path);
	g_hash_table_remove_all(seen);
	g_hash_table_remove(errors,adapter_path);
	scan_end=g_get_monotonic_time()+SCAN_SECONDS*G_USEC_PER_SEC;
	scan_timer=g_timeout_add(SCAN_SECONDS*1000,scan_expired,NULL);
	g_dbus_connection_call(c,BLUEZ,scan_adapter,ADAPTER,"StartDiscovery",NULL,NULL,
		G_DBUS_CALL_FLAGS_NO_AUTO_START,5000,watch_cancel,scan_done,GUINT_TO_POINTER(scan_timer));
	changed_soon();
}
gboolean bt_scanning(void) {return scan_adapter!=NULL;}
int bt_scan_seconds_left(void) {
	if(!bt_scanning()) return 0;
	gint64 left=scan_end-g_get_monotonic_time();
	return left>0?(int)((left+G_USEC_PER_SEC-1)/G_USEC_PER_SEC):0;
}

void bt_forget(const char *path) {
	device_request(path,FORGET);
}
void bt_clear_error(const char *path) {if(path && errors && g_hash_table_remove(errors,path)) changed_soon();}

/* ---- pairing agent ---- */
static const char agent_xml[]=
	"<node><interface name='org.bluez.Agent1'>"
	"<method name='Release'/>"
	"<method name='RequestPinCode'><arg type='o' direction='in'/><arg type='s' direction='out'/></method>"
	"<method name='DisplayPinCode'><arg type='o' direction='in'/><arg type='s' direction='in'/></method>"
	"<method name='RequestPasskey'><arg type='o' direction='in'/><arg type='u' direction='out'/></method>"
	"<method name='DisplayPasskey'><arg type='o' direction='in'/><arg type='u' direction='in'/><arg type='q' direction='in'/></method>"
	"<method name='RequestConfirmation'><arg type='o' direction='in'/><arg type='u' direction='in'/></method>"
	"<method name='RequestAuthorization'><arg type='o' direction='in'/></method>"
	"<method name='AuthorizeService'><arg type='o' direction='in'/><arg type='s' direction='in'/></method>"
	"<method name='Cancel'/>"
	"</interface></node>";

static void reject(GDBusMethodInvocation *inv) {
	g_dbus_method_invocation_return_dbus_error(inv,"org.bluez.Error.Rejected","Rejected by the user");
}
static void prompt_clear(gboolean answer_reject) {
	g_clear_handle_id(&prompt_timer,g_source_remove);
	if(prompt_call) {
		if(answer_reject) reject(prompt_call);
		prompt_call=NULL;
	}
	pairing.deadline=0;
	memset(pairing.code,0,sizeof pairing.code);
}
static void pairing_end(void) {
	prompt_clear(TRUE);
	g_clear_pointer(&pairing.path,g_free);
	g_clear_pointer(&pairing.name,g_free);
	g_clear_pointer(&pairing.error,g_free);
	pairing.prompt=BT_PROMPT_NONE;
	GDBusConnection *c=bus();
	if(agent_id && c) {
		g_dbus_connection_call(c,BLUEZ,"/org/bluez","org.bluez.AgentManager1","UnregisterAgent",
			g_variant_new("(o)",AGENT_PATH),NULL,G_DBUS_CALL_FLAGS_NO_AUTO_START,2000,NULL,NULL,NULL);
		g_dbus_connection_unregister_object(c,agent_id);
	}
	agent_id=0;
}
static gboolean prompt_expired(gpointer unused) {
	(void)unused;
	prompt_timer=0;
	bt_pair_answer(FALSE,NULL);
	return G_SOURCE_REMOVE;
}
static void prompt_wait(GDBusMethodInvocation *inv,enum bt_prompt kind) {
	prompt_clear(TRUE);
	prompt_call=inv;
	pairing.prompt=kind;
	pairing.deadline=g_get_monotonic_time()+PROMPT_SECONDS*G_USEC_PER_SEC;
	prompt_timer=g_timeout_add_seconds(PROMPT_SECONDS,prompt_expired,NULL);
}
static void agent_call(GDBusConnection *c,const char *sender,const char *path,const char *iface,const char *method,
		GVariant *params,GDBusMethodInvocation *inv,gpointer data) {
	(void)c;(void)sender;(void)path;(void)iface;(void)data;
	if(g_str_equal(method,"Release")) {g_dbus_method_invocation_return_value(inv,NULL);return;}
	if(g_str_equal(method,"Cancel")) {
		prompt_clear(FALSE);
		if(pairing.path) pairing.prompt=BT_PROMPT_WORKING;
		g_dbus_method_invocation_return_value(inv,NULL);
		changed_soon();
		return;
	}
	const char *device=NULL;
	g_variant_get_child(params,0,"&o",&device);
	// Only the device the user asked to pair gets an answer.
	if(!pairing.path || g_strcmp0(device,pairing.path)!=0) {reject(inv);return;}
	if(g_str_equal(method,"RequestAuthorization") || g_str_equal(method,"AuthorizeService")) {
		g_dbus_method_invocation_return_value(inv,NULL);
	} else if(g_str_equal(method,"DisplayPinCode")) {
		const char *pin=NULL;
		g_variant_get(params,"(&o&s)",NULL,&pin);
		prompt_clear(TRUE);
		g_strlcpy(pairing.code,pin?pin:"",sizeof pairing.code);
		pairing.prompt=BT_PROMPT_DISPLAY;
		g_dbus_method_invocation_return_value(inv,NULL);
	} else if(g_str_equal(method,"DisplayPasskey")) {
		guint32 key=0;guint16 typed=0;
		g_variant_get(params,"(&ouq)",NULL,&key,&typed);
		prompt_clear(TRUE);
		g_snprintf(pairing.code,sizeof pairing.code,"%06u",key);
		pairing.prompt=BT_PROMPT_DISPLAY;
		g_dbus_method_invocation_return_value(inv,NULL);
	} else if(g_str_equal(method,"RequestConfirmation")) {
		guint32 key=0;
		g_variant_get(params,"(&ou)",NULL,&key);
		prompt_wait(inv,BT_PROMPT_CONFIRM);
		g_snprintf(pairing.code,sizeof pairing.code,"%06u",key);
	} else if(g_str_equal(method,"RequestPinCode")) {
		prompt_wait(inv,BT_PROMPT_PIN);
	} else if(g_str_equal(method,"RequestPasskey")) {
		prompt_wait(inv,BT_PROMPT_PASSKEY);
	} else reject(inv);
	changed_soon();
}
static const GDBusInterfaceVTable agent_vtable={agent_call,NULL,NULL,{0}};

void bt_pair_answer(gboolean accept,const char *entry) {
	if(!pairing.path) return;
	if(!prompt_call) {
		// A displayed code needs no answer; rejecting cancels the pairing.
		if(!accept) call(pairing.path,DEVICE,"CancelPairing",NULL,5000,NULL,NULL);
		return;
	}
	GDBusMethodInvocation *inv=prompt_call;
	prompt_call=NULL;
	enum bt_prompt kind=pairing.prompt;
	prompt_clear(FALSE);
	pairing.prompt=BT_PROMPT_WORKING;
	if(!accept) {reject(inv);changed_soon();return;}
	if(kind==BT_PROMPT_PIN) g_dbus_method_invocation_return_value(inv,g_variant_new("(s)",entry?entry:""));
	else if(kind==BT_PROMPT_PASSKEY) g_dbus_method_invocation_return_value(inv,g_variant_new("(u)",(guint32)strtoul(entry?entry:"0",NULL,10)));
	else g_dbus_method_invocation_return_value(inv,NULL);
	changed_soon();
}
const struct bt_pairing *bt_pairing(void) {return &pairing;}

static void pair_done(GObject *source,GAsyncResult *result,gpointer data) {
	char *path=data;
	g_autoptr(GError) e=NULL;
	g_autoptr(GVariant) reply=g_dbus_connection_call_finish(G_DBUS_CONNECTION(source),result,&e);
	if(e && cancelled(e)) {g_free(path);return;}
	g_autofree char *remote=e?g_dbus_error_get_remote_error(e):NULL;
	gboolean ok=!e || (remote && g_str_has_suffix(remote,"AlreadyExists"));
	g_hash_table_remove(busy,path);
	if(ok) {
		// Trust the new device so it can reconnect, then connect it.
		set_property(path,DEVICE,"Trusted",g_variant_new_boolean(TRUE),NULL,NULL);
		bt_connect(path,TRUE);
	} else g_hash_table_replace(errors,g_strdup(path),error_text("pair",e));
	if(g_strcmp0(pairing.path,path)==0) pairing_end();
	g_free(path);
	changed_soon();
}
static void agent_ready(GObject *source,GAsyncResult *result,gpointer data) {
	char *path=data;
	g_autoptr(GError) e=NULL;
	g_autoptr(GVariant) reply=g_dbus_connection_call_finish(G_DBUS_CONNECTION(source),result,&e);
	if(e && cancelled(e)) {g_free(path);return;}
	g_autofree char *remote=e?g_dbus_error_get_remote_error(e):NULL;
	if(e && !(remote && g_str_has_suffix(remote,"AlreadyExists"))) {
		g_hash_table_remove(busy,path);
		g_hash_table_replace(errors,g_strdup(path),error_text("pair",e));
		pairing_end();
		g_free(path);
		changed_soon();
		return;
	}
	g_dbus_connection_call(G_DBUS_CONNECTION(source),BLUEZ,path,DEVICE,"Pair",NULL,NULL,G_DBUS_CALL_FLAGS_NO_AUTO_START,
		PAIR_TIMEOUT,cancel,pair_done,path);
}
void bt_pair(const char *path) {
	GDBusConnection *c=bus();
	if(!c || !path || pairing.path || g_hash_table_contains(busy,path)) return;
	bt_scan(FALSE);
	g_autoptr(GError) e=NULL;
	g_autoptr(GDBusNodeInfo) info=g_dbus_node_info_new_for_xml(agent_xml,&e);
	if(info) agent_id=g_dbus_connection_register_object(c,AGENT_PATH,info->interfaces[0],&agent_vtable,NULL,NULL,&e);
	if(!agent_id) {
		g_hash_table_replace(errors,g_strdup(path),g_strdup("Could not pair: no pairing agent"));
		changed_soon();
		return;
	}
	pairing.path=g_strdup(path);
	for(guint i=0;i<nearby_list->len;i++) {
		struct bt_device *d=g_ptr_array_index(nearby_list,i);
		if(g_str_equal(d->path,path)) pairing.name=g_strdup(d->name);
	}
	if(!pairing.name) pairing.name=g_strdup("device");
	pairing.prompt=BT_PROMPT_WORKING;
	g_hash_table_remove(errors,path);
	g_hash_table_replace(busy,g_strdup(path),g_strdup("Pairing…"));
	g_dbus_connection_call(c,BLUEZ,"/org/bluez","org.bluez.AgentManager1","RegisterAgent",
		g_variant_new("(os)",AGENT_PATH,"DisplayYesNo"),NULL,G_DBUS_CALL_FLAGS_NO_AUTO_START,5000,cancel,agent_ready,g_strdup(path));
	changed_soon();
}
void bt_cancel(const char *path) {
	if(!path) return;
	if(g_strcmp0(pairing.path,path)==0) {call(path,DEVICE,"CancelPairing",NULL,5000,NULL,NULL);return;}
	const char *work=busy?g_hash_table_lookup(busy,path):NULL;
	if(work && g_str_has_prefix(work,"Connecting")) call(path,DEVICE,"Disconnect",NULL,5000,NULL,NULL);
}

/* ---- lifetime ---- */
// One object watch serves the board and the Home map.
static void manager_ready(GObject *source,GAsyncResult *result,gpointer data) {
	(void)source;(void)data;
	g_autoptr(GError) e=NULL;
	GDBusObjectManager *m=g_dbus_object_manager_client_new_for_bus_finish(result,&e);
	if(e && cancelled(e)) return;
	if(!active && !watching) {g_clear_object(&m);return;}
	manager=m;
	if(!manager) {
		// No system bus: let the next start try again.
		g_clear_object(&watch_cancel);
		state=BT_NO_ADAPTER;changed_soon();return;
	}
	g_signal_connect_swapped(manager,"object-added",G_CALLBACK(any_signal),NULL);
	g_signal_connect_swapped(manager,"object-removed",G_CALLBACK(any_signal),NULL);
	g_signal_connect_swapped(manager,"interface-added",G_CALLBACK(any_signal),NULL);
	g_signal_connect_swapped(manager,"interface-removed",G_CALLBACK(any_signal),NULL);
	g_signal_connect_swapped(manager,"interface-proxy-properties-changed",G_CALLBACK(any_signal),NULL);
	g_signal_connect_swapped(manager,"notify::name-owner",G_CALLBACK(any_signal),NULL);
	changed_soon();
}

static void client_start(void) {
	if(!busy) {
		busy=g_hash_table_new_full(g_str_hash,g_str_equal,g_free,g_free);
		errors=g_hash_table_new_full(g_str_hash,g_str_equal,g_free,g_free);
		seen=g_hash_table_new_full(g_str_hash,g_str_equal,g_free,NULL);
		settling=g_hash_table_new_full(g_str_hash,g_str_equal,NULL,request_free);
	}
	if(watch_cancel) {
		// Already watching: hand the newcomer the current state.
		if(manager) changed_soon();
		return;
	}
	state=BT_LOADING;
	watch_cancel=g_cancellable_new();
	g_dbus_object_manager_client_new_for_bus(G_BUS_TYPE_SYSTEM,G_DBUS_OBJECT_MANAGER_CLIENT_FLAGS_DO_NOT_AUTO_START,
		BLUEZ,"/",NULL,NULL,NULL,watch_cancel,manager_ready,NULL);
}
static void client_stop(void) {
	bt_scan(FALSE);
	if(watch_cancel) g_cancellable_cancel(watch_cancel);
	g_clear_object(&watch_cancel);
	g_clear_handle_id(&changed_timer,g_source_remove);
	if(manager) g_signal_handlers_disconnect_by_func(manager,G_CALLBACK(any_signal),NULL);
	g_clear_object(&manager);
	if(settling) g_hash_table_remove_all(settling);
	if(busy) g_hash_table_remove_all(busy);
	if(errors) g_hash_table_remove_all(errors);
	g_hash_table_remove_all(seen);
	g_clear_pointer(&linked,g_hash_table_unref);
	discovering=FALSE;
	rebuild();
	state=BT_LOADING;
}

void bt_start(void (*changed)(void)) {
	on_changed=changed;
	if(active) return;
	active=TRUE;
	if(!cancel) cancel=g_cancellable_new();
	client_start();
}

void bt_stop(void) {
	if(!active) return;
	active=FALSE;
	if(pairing.path) {
		call(pairing.path,DEVICE,"CancelPairing",NULL,2000,NULL,NULL);
		g_hash_table_remove(busy,pairing.path);
		pairing_end();
	}
	if(cancel) g_cancellable_cancel(cancel);
	g_clear_object(&cancel);
	powering=FALSE;
	if(adapter_path) g_hash_table_remove(errors,adapter_path);
	if(!watching) client_stop();
	else changed_soon();
}

void bt_watch(void (*changed)(void)) {
	on_watch=changed;
	watching=changed!=NULL;
	if(watching) client_start();
	else if(!active) client_stop();
}

enum bt_state bt_state(const char **adapter) {
	if(adapter) *adapter=adapter_label;
	return state;
}
gboolean bt_powering(void) {return powering;}
const char *bt_adapter_error(void) {return adapter_path && errors?g_hash_table_lookup(errors,adapter_path):NULL;}
GPtrArray *bt_paired(void) {if(!paired_list) rebuild();return paired_list;}
GPtrArray *bt_unnamed(void) {if(!unnamed_list) rebuild();return unnamed_list;}
GPtrArray *bt_nearby(int *unnamed) {
	if(!nearby_list) rebuild();
	if(unnamed) *unnamed=unnamed_count;
	return nearby_list;
}
