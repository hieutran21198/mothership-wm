//go:build linux && cgo && panel

#include "systems-wifi.h"
#include <stdlib.h>
#include <string.h>

#define NM "org.freedesktop.NetworkManager"
#define NM_PATH "/org/freedesktop/NetworkManager"
#define NM_DEVICE NM ".Device"
#define NM_WIRELESS NM ".Device.Wireless"
#define NM_AP NM ".AccessPoint"
#define NM_ACTIVE NM ".Connection.Active"
#define NM_IP4 NM ".IP4Config"
#define NM_SETTINGS_CONN NM ".Settings.Connection"
#define SETTINGS_PREFIX NM_PATH "/Settings/"
enum { DEVICE_TYPE_WIFI=2 };
enum { ST_UNAVAILABLE=20, ST_DISCONNECTED=30, ST_PREPARE=40, ST_CONFIG=50, ST_NEED_AUTH=60, ST_IP_CONFIG=70,
	ST_IP_CHECK=80, ST_SECONDARIES=90, ST_ACTIVATED=100, ST_DEACTIVATING=110, ST_FAILED=120 };
enum { REASON_NO_SECRETS=7, REASON_SUPPLICANT_DISCONNECT=8, REASON_SUPPLICANT_CONFIG=9, REASON_SUPPLICANT_FAILED=10,
	REASON_SUPPLICANT_TIMEOUT=11, REASON_SSID_NOT_FOUND=53 };
enum { SCAN_MIN_MS=2000, SCAN_MAX_MS=15000, CONNECT_TIMEOUT=90000, SETTLE_MS=5000 };
// 802-11 security flags (NM80211ApSecurityFlags) and AP flags.
enum { AP_PRIVACY=0x1, KM_PSK=0x100, KM_8021X=0x200, KM_SAE=0x400, KM_OWE=0x800, KM_OWE_TM=0x1000, KM_SUITE_B=0x2000 };

static GDBusObjectManager *manager;
static GCancellable *cancel,*watch_cancel;
static void (*on_changed)(void),(*on_watch)(void);
static gboolean active,watching,toggling;
static enum wifi_state state=WIFI_LOADING;
static enum wifi_connectivity connectivity;
static GPtrArray *list;
static int hidden_count;
static char *device_path,*iface_name,*address,*check_uri;
static guint device_state;
// key -> busy status; key -> error ("" key for the radio); settings path -> SSID hex.
static GHashTable *busy,*errors,*saved;
static guint changed_timer,scan_timer,scan_min_timer,settle_timer;
static gboolean scanning,scan_reported;
static gint64 scan_since,scan_last;
// The one connect in flight.
static struct { char *key,*created; gboolean secured; } pending;
// Networks whose saved password NetworkManager rejected: ask again.
static GHashTable *retry;
static char *settle_key;  // a disconnect or forget waiting for NetworkManager to report it
static void changed_soon(void);

static void network_free(gpointer p) {
	struct wifi_network *n=p;
	g_free(n->key);g_free(n->ssid);g_free(n->ap_path);g_free(n->connection);g_free(n->status);g_free(n->error);
	g_free(n->security_label);g_free(n);
}
static GDBusConnection *bus(void) {
	return manager?g_dbus_object_manager_client_get_connection(G_DBUS_OBJECT_MANAGER_CLIENT(manager)):NULL;
}
static GDBusInterface *iface_at(const char *path,const char *name) {
	return manager && path && g_variant_is_object_path(path)?g_dbus_object_manager_get_interface(manager,path,name):NULL;
}
static GVariant *cached(GDBusInterface *i,const char *name) {
	return i?g_dbus_proxy_get_cached_property(G_DBUS_PROXY(i),name):NULL;
}
static guint32 prop_u32(GDBusInterface *i,const char *name) {
	g_autoptr(GVariant) v=cached(i,name);
	if(v && g_variant_is_of_type(v,G_VARIANT_TYPE_UINT32)) return g_variant_get_uint32(v);
	if(v && g_variant_is_of_type(v,G_VARIANT_TYPE_BYTE)) return g_variant_get_byte(v);
	return 0;
}
static gint64 prop_i64(GDBusInterface *i,const char *name) {
	g_autoptr(GVariant) v=cached(i,name);
	return v && g_variant_is_of_type(v,G_VARIANT_TYPE_INT64)?g_variant_get_int64(v):-1;
}
static gboolean prop_flag(GDBusInterface *i,const char *name) {
	g_autoptr(GVariant) v=cached(i,name);
	return v && g_variant_is_of_type(v,G_VARIANT_TYPE_BOOLEAN) && g_variant_get_boolean(v);
}
static char *prop_text(GDBusInterface *i,const char *name) {
	g_autoptr(GVariant) v=cached(i,name);
	if(!v || !(g_variant_is_of_type(v,G_VARIANT_TYPE_STRING) || g_variant_is_of_type(v,G_VARIANT_TYPE_OBJECT_PATH))) return NULL;
	const char *s=g_variant_get_string(v,NULL);
	return *s && g_strcmp0(s,"/")!=0?g_strdup(s):NULL;
}
static char *hex_of(const guint8 *b,gsize n) {
	GString *s=g_string_sized_new(n*2);
	for(gsize i=0;i<n;i++) g_string_append_printf(s,"%02x",b[i]);
	return g_string_free(s,FALSE);
}
// SSID bytes as hex and as display text.
static char *ssid_of(GVariant *ay,char **display) {
	if(display) *display=NULL;
	if(!ay || !g_variant_is_of_type(ay,G_VARIANT_TYPE_BYTESTRING)) return NULL;
	gsize n=0;
	const guint8 *b=g_variant_get_fixed_array(ay,&n,1);
	if(!n) return NULL;
	if(display) *display=g_utf8_make_valid((const char *)b,n);
	return hex_of(b,n);
}

/* ---- saved connection profiles ---- */
static void settings_done(GObject *source,GAsyncResult *result,gpointer data) {
	char *path=data;
	g_autoptr(GError) e=NULL;
	g_autoptr(GVariant) reply=g_dbus_connection_call_finish(G_DBUS_CONNECTION(source),result,&e);
	if(e && g_error_matches(e,G_IO_ERROR,G_IO_ERROR_CANCELLED)) {g_free(path);return;}
	g_autoptr(GVariant) all=reply?g_variant_get_child_value(reply,0):NULL;
	g_autoptr(GVariant) wifi=all?g_variant_lookup_value(all,"802-11-wireless",G_VARIANT_TYPE_VARDICT):NULL;
	g_autoptr(GVariant) ssid=wifi?g_variant_lookup_value(wifi,"ssid",G_VARIANT_TYPE_BYTESTRING):NULL;
	const char *mode=NULL;
	if(wifi) g_variant_lookup(wifi,"mode","&s",&mode);
	char *hex=ssid?ssid_of(ssid,NULL):NULL;
	if(saved && hex && (!mode || g_str_equal(mode,"infrastructure"))) g_hash_table_replace(saved,path,hex);
	else {if(saved) g_hash_table_remove(saved,path);g_free(path);g_free(hex);}
	changed_soon();
}
static void fetch_settings(const char *path) {
	GDBusConnection *c=bus();
	if(!c || !g_str_has_prefix(path,SETTINGS_PREFIX)) return;
	g_dbus_connection_call(c,NM,path,NM_SETTINGS_CONN,"GetSettings",NULL,NULL,G_DBUS_CALL_FLAGS_NO_AUTO_START,
		5000,watch_cancel,settings_done,g_strdup(path));
}
static void fetch_all_settings(void) {
	if(!manager) return;
	GList *objects=g_dbus_object_manager_get_objects(manager);
	for(GList *l=objects;l;l=l->next) {
		g_autoptr(GDBusInterface) i=g_dbus_object_get_interface(l->data,NM_SETTINGS_CONN);
		if(i) fetch_settings(g_dbus_object_get_object_path(l->data));
	}
	g_list_free_full(objects,g_object_unref);
}

/* ---- model ---- */
static enum wifi_security security_of(guint32 flags,guint32 wpa,guint32 rsn,char **label) {
	guint32 km=wpa|rsn;
	enum wifi_security s;const char *l;
	if(km&(KM_8021X|KM_SUITE_B)) {s=WIFI_ENTERPRISE;l="Enterprise";}
	else if((km&KM_SAE) && (km&KM_PSK)) {s=WIFI_WPA_PSK;l="WPA2/WPA3";}
	else if(km&KM_SAE) {s=WIFI_SAE;l="WPA3";}
	else if(km&KM_PSK) {s=WIFI_WPA_PSK;l=rsn?"WPA2":"WPA";}
	else if(km&(KM_OWE|KM_OWE_TM)) {s=WIFI_OWE;l="Enhanced open";}
	else if(flags&AP_PRIVACY) {s=WIFI_WEP;l="WEP";}
	else {s=WIFI_OPEN;l="Open";}
	if(label) *label=g_strdup(l);
	return s;
}
static int channel_of(int mhz,double *band) {
	if(mhz>=5925) {*band=6;return (mhz-5950)/5;}
	if(mhz>=4900) {*band=5;return (mhz-5000)/5;}
	*band=2.4;
	return mhz==2484?14:(mhz-2407)/5;
}
static int by_rank(gconstpointer a,gconstpointer b) {
	const struct wifi_network *x=*(struct wifi_network **)a,*y=*(struct wifi_network **)b;
	if(x->connected!=y->connected) return x->connected?-1:1;
	if(x->saved!=y->saved) return x->saved?-1:1;
	if(x->strength!=y->strength) return y->strength-x->strength;
	return g_utf8_collate(x->ssid,y->ssid);
}
// The managed Wi-Fi device to use: the one carrying the primary connection,
// else one that is connecting or connected, else one that is available.
static GDBusInterface *pick_device(GDBusInterface *nm) {
	GDBusInterface *best=NULL;int best_rank=-1;
	g_autofree char *primary=prop_text(nm,"PrimaryConnection");
	g_autoptr(GDBusInterface) pc=iface_at(primary,NM_ACTIVE);
	g_autoptr(GVariant) primary_devices=cached(pc,"Devices");
	GList *objects=g_dbus_object_manager_get_objects(manager);
	for(GList *l=objects;l;l=l->next) {
		GDBusInterface *d=g_dbus_object_get_interface(l->data,NM_DEVICE);
		if(!d) continue;
		guint32 st=prop_u32(d,"State");
		if(prop_u32(d,"DeviceType")!=DEVICE_TYPE_WIFI || !prop_flag(d,"Managed")) {g_object_unref(d);continue;}
		int rank=st>=ST_PREPARE && st<=ST_ACTIVATED?2:st>ST_UNAVAILABLE?1:0;
		const char *path=g_dbus_object_get_object_path(l->data);
		if(primary_devices && g_variant_is_of_type(primary_devices,G_VARIANT_TYPE_OBJECT_PATH_ARRAY)) {
			GVariantIter it;const char *p;
			g_variant_iter_init(&it,primary_devices);
			while(g_variant_iter_next(&it,"&o",&p)) if(g_str_equal(p,path)) rank=3;
		}
		// The device with a pending connect keeps it.
		if(g_strcmp0(path,device_path)==0 && pending.key) rank=4;
		if(rank>best_rank) {if(best) g_object_unref(best);best=d;best_rank=rank;}
		else g_object_unref(d);
	}
	g_list_free_full(objects,g_object_unref);
	return best;
}
static enum wifi_stage stage_of(guint32 st) {
	if(st==ST_PREPARE || st==ST_CONFIG) return WIFI_STAGE_ASSOCIATING;
	if(st==ST_NEED_AUTH) return WIFI_STAGE_AUTHENTICATING;
	if(st>=ST_IP_CONFIG && st<=ST_SECONDARIES) return WIFI_STAGE_ADDRESS;
	if(st==ST_ACTIVATED) return WIFI_STAGE_CONNECTED;
	if(st==ST_DEACTIVATING) return WIFI_STAGE_DISCONNECTING;
	return WIFI_STAGE_NONE;
}
static const char *stage_text[]={NULL,"Associating…","Authenticating…","Getting address…",NULL,"Disconnecting…"};

static void rebuild(void) {
	if(!list) list=g_ptr_array_new_with_free_func(network_free);
	g_ptr_array_set_size(list,0);
	hidden_count=0;
	g_autofree char *previous=g_steal_pointer(&device_path);
	g_clear_pointer(&iface_name,g_free);
	g_clear_pointer(&address,g_free);g_clear_pointer(&check_uri,g_free);
	device_state=0;connectivity=WIFI_NET_UNKNOWN;
	if(!manager) return;
	g_autofree char *owner=g_dbus_object_manager_client_get_name_owner(G_DBUS_OBJECT_MANAGER_CLIENT(manager));
	if(!owner) {state=WIFI_NO_SERVICE;return;}
	g_autoptr(GDBusInterface) nm=iface_at(NM_PATH,NM);
	switch(prop_u32(nm,"Connectivity")) {
	case 1: connectivity=WIFI_NET_NONE;break;
	case 2: connectivity=WIFI_NET_PORTAL;break;
	case 3: connectivity=WIFI_NET_LIMITED;break;
	case 4: connectivity=WIFI_NET_FULL;break;
	default: connectivity=WIFI_NET_UNKNOWN;
	}
	check_uri=prop_text(nm,"ConnectivityCheckUri");
	device_path=g_steal_pointer(&previous);   // pick_device keeps a device with a pending connect
	g_autoptr(GDBusInterface) dev=pick_device(nm);
	g_clear_pointer(&device_path,g_free);
	if(!dev) {state=WIFI_NO_ADAPTER;return;}
	device_path=g_strdup(g_dbus_proxy_get_object_path(G_DBUS_PROXY(dev)));
	iface_name=prop_text(dev,"IpInterface");
	if(!iface_name) iface_name=prop_text(dev,"Interface");
	device_state=prop_u32(dev,"State");
	if(!prop_flag(nm,"WirelessHardwareEnabled")) state=WIFI_BLOCKED;
	else if(!prop_flag(nm,"WirelessEnabled")) state=WIFI_OFF;
	else state=WIFI_ON;
	if(state!=WIFI_ON) return;
	g_autoptr(GDBusInterface) wl=iface_at(device_path,NM_WIRELESS);
	g_autofree char *active_ap=prop_text(wl,"ActiveAccessPoint");
	// The profile being activated or active on this device, by SSID.
	g_autofree char *active_conn=prop_text(dev,"ActiveConnection");
	g_autoptr(GDBusInterface) ac=iface_at(active_conn,NM_ACTIVE);
	g_autofree char *active_profile=prop_text(ac,"Connection");
	const char *active_hex=active_profile?g_hash_table_lookup(saved,active_profile):NULL;
	g_autofree char *active_ap_hex=NULL;
	if(active_ap) {
		g_autoptr(GDBusInterface) a=iface_at(active_ap,NM_AP);
		g_autoptr(GVariant) ay=cached(a,"Ssid");
		active_ap_hex=ssid_of(ay,NULL);
	}
	if(!active_hex) active_hex=active_ap_hex;
	g_autofree char *ip4=prop_text(dev,"Ip4Config");
	g_autoptr(GDBusInterface) ip=device_state==ST_ACTIVATED?iface_at(ip4,NM_IP4):NULL;
	g_autoptr(GVariant) data=cached(ip,"AddressData");
	if(data && g_variant_is_of_type(data,G_VARIANT_TYPE("aa{sv}")) && g_variant_n_children(data)) {
		g_autoptr(GVariant) first=g_variant_get_child_value(data,0);
		g_variant_lookup(first,"address","s",&address);
	}

	g_autoptr(GHashTable) by_key=g_hash_table_new(g_str_hash,g_str_equal);
	g_autoptr(GVariant) aps=cached(wl,"AccessPoints");
	if(aps && g_variant_is_of_type(aps,G_VARIANT_TYPE_OBJECT_PATH_ARRAY)) {
		GVariantIter it;const char *path;
		g_variant_iter_init(&it,aps);
		while(g_variant_iter_next(&it,"&o",&path)) {
			g_autoptr(GDBusInterface) a=iface_at(path,NM_AP);
			if(!a) continue;
			g_autoptr(GVariant) ay=cached(a,"Ssid");
			char *display=NULL;
			g_autofree char *hex=ssid_of(ay,&display);
			if(!hex) {hidden_count++;continue;}
			char *label=NULL;
			enum wifi_security sec=security_of(prop_u32(a,"Flags"),prop_u32(a,"WpaFlags"),prop_u32(a,"RsnFlags"),&label);
			g_autofree char *key=g_strdup_printf("%s/%d",hex,sec);
			int strength=(int)prop_u32(a,"Strength"),freq=(int)prop_u32(a,"Frequency");
			struct wifi_network *n=g_hash_table_lookup(by_key,key);
			if(!n) {
				n=g_new0(struct wifi_network,1);
				n->key=g_steal_pointer(&key);n->ssid=display;n->security=sec;n->security_label=label;n->strength=-1;
				g_hash_table_insert(by_key,n->key,n);
				g_ptr_array_add(list,n);
				display=NULL;label=NULL;
			}
			g_free(display);g_free(label);
			n->ap_count++;
			gboolean is_active=g_strcmp0(path,active_ap)==0;
			if(strength>n->strength || is_active) {
				// The access point in use wins, so the card shows its band.
				if(!(n->ap_path && g_strcmp0(n->ap_path,active_ap)==0)) {
					g_free(n->ap_path);n->ap_path=g_strdup(path);
					n->strength=strength;n->frequency=freq;
					n->channel=channel_of(freq,&n->band);
				}
			}
			if(is_active && device_state==ST_ACTIVATED) n->connected=TRUE;
		}
	}
	for(guint i=0;i<list->len;i++) {
		struct wifi_network *n=g_ptr_array_index(list,i);
		g_autofree char *hex=g_strndup(n->key,strchr(n->key,'/')-n->key);
		GHashTableIter it;gpointer path,value;
		g_hash_table_iter_init(&it,saved);
		while(g_hash_table_iter_next(&it,&path,&value)) if(g_str_equal(value,hex)) {
			g_free(n->connection);n->connection=g_strdup(path);
			if(g_strcmp0(path,active_profile)==0) break;
		}
		// The profile in use is saved even before its settings arrive.
		if(!n->connection && active_profile && (n->connected || g_strcmp0(pending.key,n->key)==0))
			n->connection=g_strdup(active_profile);
		n->saved=n->connection!=NULL;
		n->supported=n->security!=WIFI_WEP && n->security!=WIFI_ENTERPRISE;
		n->needs_password=(n->security==WIFI_WPA_PSK || n->security==WIFI_SAE) &&
			(!n->saved || g_hash_table_contains(retry,n->key));
		gboolean mine=g_strcmp0(pending.key,n->key)==0;
		if(mine || (active_hex && g_str_equal(active_hex,hex) && !pending.key)) n->stage=stage_of(device_state);
		if(mine && n->stage==WIFI_STAGE_NONE) n->stage=WIFI_STAGE_ASSOCIATING;
		const char *work=g_hash_table_lookup(busy,n->key);
		n->busy=work!=NULL;
		n->error=g_strdup(g_hash_table_lookup(errors,n->key));
		if(n->connected) n->stage=WIFI_STAGE_CONNECTED;
		if(n->stage==WIFI_STAGE_CONNECTED)
			n->status=g_strdup(connectivity==WIFI_NET_PORTAL?"Connected · sign-in required":
				connectivity==WIFI_NET_NONE || connectivity==WIFI_NET_LIMITED?"Connected · no internet":"Connected");
		else if(n->stage!=WIFI_STAGE_NONE) n->status=g_strdup(stage_text[n->stage]);
		else if(work) n->status=g_strdup(work);
		else n->status=g_strdup(n->saved?"Saved · not connected":"Not connected");
	}
	g_ptr_array_sort(list,by_rank);
}

static gboolean emit_changed(gpointer unused) {
	(void)unused;
	changed_timer=0;
	rebuild();
	if(scanning) {
		g_autoptr(GDBusInterface) wl=iface_at(device_path,NM_WIRELESS);
		if(prop_i64(wl,"LastScan")!=scan_last) scan_reported=TRUE;
		if(scan_reported && !scan_min_timer) {
			scanning=FALSE;
			g_clear_handle_id(&scan_timer,g_source_remove);
		}
		if(state!=WIFI_ON) {scanning=FALSE;g_clear_handle_id(&scan_timer,g_source_remove);g_clear_handle_id(&scan_min_timer,g_source_remove);}
	}
	if(settle_key) {
		const struct wifi_network *n=wifi_find(settle_key);
		if(!n || (!n->connected && n->stage==WIFI_STAGE_NONE && g_str_equal(g_hash_table_lookup(busy,settle_key)?:"","Disconnecting…")) ||
				(!n->saved && g_str_equal(g_hash_table_lookup(busy,settle_key)?:"","Forgetting…"))) {
			g_hash_table_remove(busy,settle_key);
			g_clear_pointer(&settle_key,g_free);
			g_clear_handle_id(&settle_timer,g_source_remove);
			rebuild();
		}
	}
	if(active && on_changed) on_changed();
	if(watching && on_watch) on_watch();
	return G_SOURCE_REMOVE;
}
static void changed_soon(void) {
	if(!changed_timer) changed_timer=g_timeout_add(60,emit_changed,NULL);
}

static char *error_text(const char *verb,GError *e) {
	g_autofree char *remote=g_dbus_error_get_remote_error(e);
	g_dbus_error_strip_remote_error(e);
	const char *why=e->message;
	if(remote && (g_str_has_suffix(remote,"PermissionDenied") || strstr(remote,"NotAuthorized"))) why="not allowed by the system";
	else if(g_error_matches(e,G_IO_ERROR,G_IO_ERROR_TIMED_OUT)) why="no response";
	return g_strdup_printf("Could not %s: %s",verb,why);
}
static gboolean cancelled(GError *e) {return g_error_matches(e,G_IO_ERROR,G_IO_ERROR_CANCELLED);}
static void set_error(const char *key,char *text) {
	if(text) g_hash_table_replace(errors,g_strdup(key?key:""),text);
	else g_hash_table_remove(errors,key?key:"");
}
static void delete_profile(const char *path) {
	GDBusConnection *c=bus();
	if(c && path) g_dbus_connection_call(c,NM,path,NM_SETTINGS_CONN,"Delete",NULL,NULL,
		G_DBUS_CALL_FLAGS_NO_AUTO_START,5000,NULL,NULL,NULL);
}
static void pending_end(void) {
	if(pending.key) g_hash_table_remove(busy,pending.key);
	g_clear_pointer(&pending.key,g_free);
	g_clear_pointer(&pending.created,g_free);
	pending.secured=FALSE;
}

/* ---- device state ---- */
static void device_state_changed(guint32 now,guint32 reason) {
	if(!pending.key) return;
	if(now==ST_ACTIVATED) {
		g_hash_table_remove(retry,pending.key);
		pending_end();
	} else if(now==ST_FAILED) {
		char *why;
		if(pending.secured && (reason==REASON_NO_SECRETS || reason==REASON_SUPPLICANT_DISCONNECT ||
				reason==REASON_SUPPLICANT_CONFIG || reason==REASON_SUPPLICANT_FAILED)) {
			why=g_strdup("Wrong password. Try again.");
			g_hash_table_add(retry,g_strdup(pending.key));
		} else if(reason==REASON_SSID_NOT_FOUND || reason==REASON_SUPPLICANT_TIMEOUT)
			why=g_strdup("Could not connect: the network is out of reach.");
		else why=g_strdup_printf("Could not connect: NetworkManager reported failure (reason %u).",reason);
		set_error(pending.key,why);
		// A profile created for this attempt goes with it.
		delete_profile(pending.created);
		pending_end();
	}
	changed_soon();
}
static void proxy_signal(GDBusObjectManagerClient *m,GDBusObjectProxy *object,GDBusProxy *proxy,
		const char *sender,const char *signal,GVariant *params,gpointer data) {
	(void)m;(void)object;(void)sender;(void)data;
	const char *iface=g_dbus_proxy_get_interface_name(proxy),*path=g_dbus_proxy_get_object_path(proxy);
	if(g_str_equal(iface,NM_DEVICE) && g_str_equal(signal,"StateChanged") && g_strcmp0(path,device_path)==0) {
		guint32 now=0,old=0,reason=0;
		g_variant_get(params,"(uuu)",&now,&old,&reason);
		device_state_changed(now,reason);
	} else if(g_str_equal(iface,NM_SETTINGS_CONN) && g_str_equal(signal,"Updated")) fetch_settings(path);
	else changed_soon();
}
static void object_added(GDBusObjectManager *m,GDBusObject *object,gpointer data) {
	(void)m;(void)data;
	fetch_settings(g_dbus_object_get_object_path(object));
	changed_soon();
}
static void object_removed(GDBusObjectManager *m,GDBusObject *object,gpointer data) {
	(void)m;(void)data;
	if(saved) g_hash_table_remove(saved,g_dbus_object_get_object_path(object));
	changed_soon();
}
static void any_signal(void) {changed_soon();}

/* ---- actions ---- */
static gboolean scan_min_done(gpointer unused) {
	(void)unused;scan_min_timer=0;
	if(scan_reported) {scanning=FALSE;g_clear_handle_id(&scan_timer,g_source_remove);}
	changed_soon();
	return G_SOURCE_REMOVE;
}
static gboolean scan_expired(gpointer unused) {
	(void)unused;scan_timer=0;scanning=FALSE;
	g_clear_handle_id(&scan_min_timer,g_source_remove);
	changed_soon();
	return G_SOURCE_REMOVE;
}
static void scan_done(GObject *source,GAsyncResult *result,gpointer data) {
	(void)data;
	g_autoptr(GError) e=NULL;
	g_autoptr(GVariant) reply=g_dbus_connection_call_finish(G_DBUS_CONNECTION(source),result,&e);
	if(!e || cancelled(e)) return;
	g_autofree char *remote=g_dbus_error_get_remote_error(e);
	// NetworkManager limits how often a scan may be requested; the list is current enough.
	if(remote && (g_str_has_suffix(remote,"NotAllowed") || g_str_has_suffix(remote,"Failed")))
		set_error(NULL,g_strdup("Scanned moments ago"));
	else set_error(NULL,error_text("scan",e));
	scan_reported=TRUE;
	changed_soon();
}
void wifi_scan(void) {
	GDBusConnection *c=bus();
	if(!c || !device_path || scanning || state!=WIFI_ON) return;
	g_autoptr(GDBusInterface) wl=iface_at(device_path,NM_WIRELESS);
	scan_last=prop_i64(wl,"LastScan");
	scanning=TRUE;scan_reported=FALSE;scan_since=g_get_monotonic_time();
	set_error(NULL,NULL);
	scan_min_timer=g_timeout_add(SCAN_MIN_MS,scan_min_done,NULL);
	scan_timer=g_timeout_add(SCAN_MAX_MS,scan_expired,NULL);
	g_dbus_connection_call(c,NM,device_path,NM_WIRELESS,"RequestScan",g_variant_new("(a{sv})",NULL),NULL,
		G_DBUS_CALL_FLAGS_NO_AUTO_START,5000,watch_cancel,scan_done,NULL);
	changed_soon();
}
gboolean wifi_scanning(void) {return scanning;}

static void enable_done(GObject *source,GAsyncResult *result,gpointer data) {
	g_autoptr(GError) e=NULL;
	g_autoptr(GVariant) reply=g_dbus_connection_call_finish(G_DBUS_CONNECTION(source),result,&e);
	if(e && cancelled(e)) return;
	toggling=FALSE;
	set_error(NULL,e?error_text(GPOINTER_TO_INT(data)?"turn Wi-Fi on":"turn Wi-Fi off",e):NULL);
	changed_soon();
}
void wifi_set_enabled(gboolean on) {
	GDBusConnection *c=bus();
	if(!c || toggling || state==WIFI_BLOCKED || state==WIFI_NO_SERVICE || state==WIFI_LOADING) return;
	toggling=TRUE;
	g_dbus_connection_call(c,NM,NM_PATH,"org.freedesktop.DBus.Properties","Set",
		g_variant_new("(ssv)",NM,"WirelessEnabled",g_variant_new_boolean(on)),NULL,G_DBUS_CALL_FLAGS_NO_AUTO_START,
		5000,watch_cancel,enable_done,GINT_TO_POINTER(on));
	changed_soon();
}
gboolean wifi_toggling(void) {return toggling;}

static void activate_done(GObject *source,GAsyncResult *result,gpointer data) {
	char *key=data;
	g_autoptr(GError) e=NULL;
	g_autoptr(GVariant) reply=g_dbus_connection_call_finish(G_DBUS_CONNECTION(source),result,&e);
	if(e && cancelled(e)) {g_free(key);return;}
	if(g_strcmp0(key,pending.key)!=0) {g_free(key);return;}
	if(e) {
		set_error(key,error_text("connect",e));
		pending_end();
	} else if(reply && g_variant_is_of_type(reply,G_VARIANT_TYPE("(oo)"))) {
		g_free(pending.created);
		g_variant_get(reply,"(oo)",&pending.created,NULL);
	}
	g_free(key);
	changed_soon();
}
static void add_and_activate(const struct wifi_network *n,const char *password) {
	GVariantBuilder all,sec;
	g_variant_builder_init(&all,G_VARIANT_TYPE("a{sa{sv}}"));
	if(n->security==WIFI_WPA_PSK || n->security==WIFI_SAE || n->security==WIFI_OWE) {
		g_variant_builder_init(&sec,G_VARIANT_TYPE_VARDICT);
		g_variant_builder_add(&sec,"{sv}","key-mgmt",g_variant_new_string(
			n->security==WIFI_SAE?"sae":n->security==WIFI_OWE?"owe":"wpa-psk"));
		if(password && n->security!=WIFI_OWE) g_variant_builder_add(&sec,"{sv}","psk",g_variant_new_string(password));
		g_variant_builder_add(&all,"{s@a{sv}}","802-11-wireless-security",g_variant_builder_end(&sec));
	}
	g_dbus_connection_call(bus(),NM,NM_PATH,NM,"AddAndActivateConnection",
		g_variant_new("(@a{sa{sv}}oo)",g_variant_builder_end(&all),device_path,n->ap_path?n->ap_path:"/"),
		G_VARIANT_TYPE("(oo)"),G_DBUS_CALL_FLAGS_NO_AUTO_START,CONNECT_TIMEOUT,watch_cancel,activate_done,g_strdup(n->key));
}
struct replace { char *key,*password; };
static void replace_done(GObject *source,GAsyncResult *result,gpointer data) {
	struct replace *r=data;
	g_autoptr(GError) e=NULL;
	g_autoptr(GVariant) reply=g_dbus_connection_call_finish(G_DBUS_CONNECTION(source),result,&e);
	if(!(e && cancelled(e)) && g_strcmp0(r->key,pending.key)==0) {
		const struct wifi_network *n=wifi_find(r->key);
		if(e) {set_error(r->key,error_text("connect",e));pending_end();changed_soon();}
		else if(n) add_and_activate(n,r->password);
		else pending_end();
	}
	if(r->password) memset(r->password,0,strlen(r->password));
	g_free(r->key);g_free(r->password);g_free(r);
}
void wifi_connect(const char *key,const char *password) {
	GDBusConnection *c=bus();
	const struct wifi_network *n=wifi_find(key);
	if(!c || !n || n->busy || pending.key || state!=WIFI_ON || !device_path) return;
	set_error(key,NULL);
	if(!n->supported) {set_error(key,g_strdup("Use the system settings to join this network."));changed_soon();return;}
	gboolean psk=n->security==WIFI_WPA_PSK || n->security==WIFI_SAE;
	if(n->needs_password && (!password || !*password)) {set_error(key,g_strdup("Enter the password."));changed_soon();return;}
	if(psk && password && *password && strlen(password)<8) {
		set_error(key,g_strdup("WPA passwords have at least 8 characters."));changed_soon();return;
	}
	pending.key=g_strdup(key);
	pending.secured=psk;
	g_hash_table_replace(busy,g_strdup(key),g_strdup("Connecting…"));
	if(n->saved && !(password && *password)) {
		g_dbus_connection_call(c,NM,NM_PATH,NM,"ActivateConnection",
			g_variant_new("(ooo)",n->connection,device_path,n->ap_path?n->ap_path:"/"),G_VARIANT_TYPE("(o)"),
			G_DBUS_CALL_FLAGS_NO_AUTO_START,CONNECT_TIMEOUT,watch_cancel,activate_done,g_strdup(key));
	} else if(n->saved) {
		// A new password for a saved network replaces its profile.
		struct replace *r=g_new0(struct replace,1);
		r->key=g_strdup(key);r->password=g_strdup(password);
		g_dbus_connection_call(c,NM,n->connection,NM_SETTINGS_CONN,"Delete",NULL,NULL,G_DBUS_CALL_FLAGS_NO_AUTO_START,
			5000,watch_cancel,replace_done,r);
	} else add_and_activate(n,password);
	changed_soon();
}

static gboolean settle_expired(gpointer unused) {
	(void)unused;settle_timer=0;
	if(settle_key) {
		const char *work=g_hash_table_lookup(busy,settle_key);
		set_error(settle_key,g_strdup_printf("Could not %s: NetworkManager did not report the change",
			work && g_str_has_prefix(work,"Forget")?"forget":"disconnect"));
		g_hash_table_remove(busy,settle_key);
		g_clear_pointer(&settle_key,g_free);
	}
	changed_soon();
	return G_SOURCE_REMOVE;
}
static void action_done(GObject *source,GAsyncResult *result,gpointer data) {
	char *key=data;
	g_autoptr(GError) e=NULL;
	g_autoptr(GVariant) reply=g_dbus_connection_call_finish(G_DBUS_CONNECTION(source),result,&e);
	if(!(e && cancelled(e)) && e && g_strcmp0(key,settle_key)==0) {
		const char *work=g_hash_table_lookup(busy,key);
		set_error(key,error_text(work && g_str_has_prefix(work,"Forget")?"forget":"disconnect",e));
		g_hash_table_remove(busy,key);
		g_clear_pointer(&settle_key,g_free);
		g_clear_handle_id(&settle_timer,g_source_remove);
	}
	g_free(key);
	changed_soon();
}
static gboolean settle_start(const char *key,const char *work) {
	if(settle_key || !key) return FALSE;
	settle_key=g_strdup(key);
	g_hash_table_replace(busy,g_strdup(key),g_strdup(work));
	set_error(key,NULL);
	settle_timer=g_timeout_add(SETTLE_MS,settle_expired,NULL);
	return TRUE;
}
void wifi_disconnect(const char *key) {
	const struct wifi_network *n=wifi_find(key);
	GDBusConnection *c=bus();
	if(!c || !n || n->busy || !n->connected || !device_path || !settle_start(key,"Disconnecting…")) return;
	g_dbus_connection_call(c,NM,device_path,NM_DEVICE,"Disconnect",NULL,NULL,G_DBUS_CALL_FLAGS_NO_AUTO_START,
		5000,watch_cancel,action_done,g_strdup(key));
	changed_soon();
}
void wifi_cancel(const char *key) {
	GDBusConnection *c=bus();
	if(!c || g_strcmp0(key,pending.key)!=0) return;
	if(device_path) g_dbus_connection_call(c,NM,device_path,NM_DEVICE,"Disconnect",NULL,NULL,
		G_DBUS_CALL_FLAGS_NO_AUTO_START,5000,NULL,NULL,NULL);
	delete_profile(pending.created);
	pending_end();
	changed_soon();
}
void wifi_forget(const char *key) {
	const struct wifi_network *n=wifi_find(key);
	GDBusConnection *c=bus();
	if(!c || !n || n->busy || !n->saved) return;
	g_autofree char *hex=g_strndup(n->key,strchr(n->key,'/')-n->key);
	if(!settle_start(key,"Forgetting…")) return;
	// Every profile for this SSID goes, so it cannot reconnect by itself.
	GHashTableIter it;gpointer path,value;
	g_hash_table_iter_init(&it,saved);
	while(g_hash_table_iter_next(&it,&path,&value)) if(g_str_equal(value,hex))
		g_dbus_connection_call(c,NM,path,NM_SETTINGS_CONN,"Delete",NULL,NULL,G_DBUS_CALL_FLAGS_NO_AUTO_START,
			5000,watch_cancel,action_done,g_strdup(key));
	g_hash_table_remove(retry,key);
	changed_soon();
}
void wifi_clear_error(const char *key) {
	if(errors && g_hash_table_remove(errors,key?key:"")) changed_soon();
}

/* ---- lifetime ---- */
static void manager_ready(GObject *source,GAsyncResult *result,gpointer data) {
	(void)source;(void)data;
	g_autoptr(GError) e=NULL;
	GDBusObjectManager *m=g_dbus_object_manager_client_new_for_bus_finish(result,&e);
	if(e && cancelled(e)) return;
	if(!active && !watching) {g_clear_object(&m);return;}
	manager=m;
	if(!manager) {g_clear_object(&watch_cancel);state=WIFI_NO_SERVICE;changed_soon();return;}
	g_signal_connect(manager,"object-added",G_CALLBACK(object_added),NULL);
	g_signal_connect(manager,"object-removed",G_CALLBACK(object_removed),NULL);
	g_signal_connect_swapped(manager,"interface-added",G_CALLBACK(any_signal),NULL);
	g_signal_connect_swapped(manager,"interface-removed",G_CALLBACK(any_signal),NULL);
	g_signal_connect_swapped(manager,"interface-proxy-properties-changed",G_CALLBACK(any_signal),NULL);
	g_signal_connect(manager,"interface-proxy-signal",G_CALLBACK(proxy_signal),NULL);
	g_signal_connect_swapped(manager,"notify::name-owner",G_CALLBACK(fetch_all_settings),NULL);
	g_signal_connect_swapped(manager,"notify::name-owner",G_CALLBACK(any_signal),NULL);
	fetch_all_settings();
	changed_soon();
}
static void client_start(void) {
	if(!busy) {
		busy=g_hash_table_new_full(g_str_hash,g_str_equal,g_free,g_free);
		errors=g_hash_table_new_full(g_str_hash,g_str_equal,g_free,g_free);
		saved=g_hash_table_new_full(g_str_hash,g_str_equal,g_free,g_free);
		retry=g_hash_table_new_full(g_str_hash,g_str_equal,g_free,NULL);
	}
	if(watch_cancel) {if(manager) changed_soon();return;}
	state=WIFI_LOADING;
	watch_cancel=g_cancellable_new();
	g_dbus_object_manager_client_new_for_bus(G_BUS_TYPE_SYSTEM,G_DBUS_OBJECT_MANAGER_CLIENT_FLAGS_DO_NOT_AUTO_START,
		NM,"/org/freedesktop",NULL,NULL,NULL,watch_cancel,manager_ready,NULL);
}
static void client_stop(void) {
	if(watch_cancel) g_cancellable_cancel(watch_cancel);
	g_clear_object(&watch_cancel);
	g_clear_handle_id(&changed_timer,g_source_remove);
	g_clear_handle_id(&scan_timer,g_source_remove);
	g_clear_handle_id(&scan_min_timer,g_source_remove);
	g_clear_handle_id(&settle_timer,g_source_remove);
	if(manager) g_signal_handlers_disconnect_matched(manager,G_SIGNAL_MATCH_DATA,0,0,NULL,NULL,NULL);
	g_clear_object(&manager);
	scanning=toggling=FALSE;
	pending_end();
	g_clear_pointer(&settle_key,g_free);
	g_hash_table_remove_all(busy);g_hash_table_remove_all(errors);g_hash_table_remove_all(saved);g_hash_table_remove_all(retry);
	rebuild();
	state=WIFI_LOADING;
}
void wifi_start(void (*changed)(void)) {
	on_changed=changed;
	if(active) return;
	active=TRUE;
	if(!cancel) cancel=g_cancellable_new();
	client_start();
}
void wifi_stop(void) {
	if(!active) return;
	active=FALSE;
	if(cancel) g_cancellable_cancel(cancel);
	g_clear_object(&cancel);
	if(!watching) client_stop();
	else changed_soon();
}
void wifi_watch(void (*changed)(void)) {
	on_watch=changed;
	watching=changed!=NULL;
	if(watching) client_start();
	else if(!active) client_stop();
}

enum wifi_state wifi_state(void) {return state;}
const char *wifi_adapter_error(void) {return errors?g_hash_table_lookup(errors,""):NULL;}
GPtrArray *wifi_networks(int *hidden) {
	if(!list) rebuild();
	if(hidden) *hidden=hidden_count;
	return list;
}
const struct wifi_network *wifi_find(const char *key) {
	if(!key || !list) return NULL;
	for(guint i=0;i<list->len;i++) {
		struct wifi_network *n=g_ptr_array_index(list,i);
		if(g_str_equal(n->key,key)) return n;
	}
	return NULL;
}
enum wifi_connectivity wifi_connectivity(void) {return connectivity;}
const char *wifi_address(void) {return address;}
void wifi_open_portal(void) {
	if(!check_uri) return;
	g_app_info_launch_default_for_uri_async(check_uri,NULL,NULL,NULL,NULL);
}
gboolean wifi_bytes(guint64 *rx,guint64 *tx) {
	if(!iface_name || strchr(iface_name,'/')) return FALSE;
	for(int k=0;k<2;k++) {
		g_autofree char *p=g_strdup_printf("/sys/class/net/%s/statistics/%s",iface_name,k?"tx_bytes":"rx_bytes"),*v=NULL;
		if(!g_file_get_contents(p,&v,NULL,NULL)) return FALSE;
		*(k?tx:rx)=g_ascii_strtoull(v,NULL,10);
	}
	return TRUE;
}
