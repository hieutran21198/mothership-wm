//go:build linux && cgo && panel

#include "systems-power.h"
#include "home-panel.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

extern char *panelSaveNightWatch(int,int);
extern void panelPowerNotice(char *,char *);
void map_pointer_night_watch(unsigned kelvin,unsigned ramp_ms);

#define UPOWER "org.freedesktop.UPower"
#define UPOWER_PATH "/org/freedesktop/UPower"
#define DEVICE "org.freedesktop.UPower.Device"
#define DISPLAY_PATH "/org/freedesktop/UPower/devices/DisplayDevice"
#define LOGIND "org.freedesktop.login1"
enum { UP_BATTERY=2, UP_CHARGING=1, UP_DISCHARGING=2, UP_EMPTY=3, UP_FULL=4, UP_PENDING_CHARGE=5,
	UP_PENDING_DISCHARGE=6, HISTORY_SECONDS=7200, HISTORY_POINTS=120, PROFILE_TIMEOUT_S=3,
	NIGHT_RAMP_MS=3000, NIGHT_DEFAULT_K=4200 };

static struct power_info info={.battery=POWER_LOADING,.health=-1,.cycles=-1,.kelvin=NIGHT_DEFAULT_K,
	.watch_start=20*60,.watch_end=7*60};
static void (*on_changed)(void);
static GDBusConnection *system_bus;
static GDBusProxy *display,*profiles;
static char *critical,*battery_path,*profile,*pending_profile,*profile_error,*degraded,*backlight_dir,*backlight_name,
	*backlight_error,*night_error;
static struct power_sample samples[POWER_HISTORY_MAX];
static guint profile_timer,night_timer,changed_idle;
static gint64 history_at;
static int warned=100,brightness_raw=-1,brightness_max,brightness_want=-1;
static unsigned night_sent=1;
static gboolean motion=TRUE,profiles_tried_legacy;

static gboolean notify_idle(gpointer unused) {
	(void)unused;
	changed_idle=0;
	if(on_changed) on_changed();
	return G_SOURCE_REMOVE;
}
static void changed(void) {if(!changed_idle) changed_idle=g_idle_add(notify_idle,NULL);}
static void sync_info(void) {
	info.critical=critical;
	info.profile=profile;info.pending_profile=pending_profile;info.profile_error=profile_error;info.degraded=degraded;
	info.backlight_name=backlight_name;info.backlight_error=backlight_error;info.night_error=night_error;
	info.history=samples;
}

/* ---------- battery ---------- */
static GVariant *prop(GDBusProxy *p,const char *name) {return p?g_dbus_proxy_get_cached_property(p,name):NULL;}
static double prop_double(GDBusProxy *p,const char *name) {
	g_autoptr(GVariant) v=prop(p,name);
	return v && g_variant_is_of_type(v,G_VARIANT_TYPE_DOUBLE)?g_variant_get_double(v):0;
}
static guint prop_uint(GDBusProxy *p,const char *name) {
	g_autoptr(GVariant) v=prop(p,name);
	return v && g_variant_is_of_type(v,G_VARIANT_TYPE_UINT32)?g_variant_get_uint32(v):0;
}
static gint64 prop_int64(GDBusProxy *p,const char *name) {
	g_autoptr(GVariant) v=prop(p,name);
	return v && g_variant_is_of_type(v,G_VARIANT_TYPE_INT64)?g_variant_get_int64(v):0;
}
static gboolean prop_bool(GDBusProxy *p,const char *name) {
	g_autoptr(GVariant) v=prop(p,name);
	return v && g_variant_is_of_type(v,G_VARIANT_TYPE_BOOLEAN) && g_variant_get_boolean(v);
}
static void notice(const char *title,const char *body) {
	char *t=g_strdup(title),*b=g_strdup(body);
	panelPowerNotice(t,b);
	g_free(t);g_free(b);
}
// One notice when discharging crosses 20% and 10%; plugging in or charging
// above the reserve arms them again.
static void warn_low(void) {
	if(info.battery!=POWER_BATTERY) return;
	int pct=(int)floor(info.percent);
	if(info.charge!=POWER_DISCHARGING || pct>POWER_RESERVE_PERCENT+2) {warned=100;return;}
	g_autofree char *span=info.to_empty>=3600?g_strdup_printf("%d h %02d m",(int)(info.to_empty/3600),(int)(info.to_empty%3600/60)):
		g_strdup_printf("%d min",(int)MAX(1,info.to_empty/60));
	g_autofree char *left=info.to_empty>0?g_strdup_printf("About %s left.",span):g_strdup("");
	if(pct<=POWER_LOW_PERCENT && warned>POWER_LOW_PERCENT) {
		warned=POWER_LOW_PERCENT;
		g_autofree char *title=g_strdup_printf("Battery at %d%%",pct);
		g_autofree char *body=critical?g_strdup_printf("%s%sUPower will %s at the critical level.",left,*left?" ":"",
			!g_ascii_strcasecmp(critical,"PowerOff")?"power off":!g_ascii_strcasecmp(critical,"Hibernate")?"hibernate":
			!g_ascii_strcasecmp(critical,"HybridSleep")?"sleep":"act"):g_strdup(*left?left:"Plug in soon.");
		notice(title,body);
		home_dock_power_ring();
	} else if(pct<=POWER_RESERVE_PERCENT && warned>POWER_RESERVE_PERCENT) {
		warned=POWER_RESERVE_PERCENT;
		g_autofree char *title=g_strdup_printf("Reserve power · %d%%",pct);
		notice(title,*left?left:"Plug in to keep working.");
	}
}
static void history_done(GObject *src,GAsyncResult *res,gpointer unused) {
	(void)unused;
	g_autoptr(GVariant) v=g_dbus_connection_call_finish(G_DBUS_CONNECTION(src),res,NULL);
	if(!v) return;
	g_autoptr(GVariantIter) it=NULL;
	g_variant_get(v,"(a(udu))",&it);
	guint32 t,state;double value;
	struct power_sample tmp[POWER_HISTORY_MAX];
	int n=0;
	// UPower lists newest first; keep the newest points, oldest first.
	while(n<POWER_HISTORY_MAX && g_variant_iter_next(it,"(udu)",&t,&value,&state)) {
		(void)state;
		if(t && value>=0 && value<=100) tmp[n++]=(struct power_sample){t,value};
	}
	for(int i=0;i<n;i++) samples[i]=tmp[n-1-i];
	info.history_len=n;
	changed();
}
static void refresh_history(void) {
	if(!system_bus || !battery_path) return;
	history_at=g_get_monotonic_time();
	g_dbus_connection_call(system_bus,UPOWER,battery_path,DEVICE,"GetHistory",
		g_variant_new("(suu)","charge",(guint32)HISTORY_SECONDS,(guint32)HISTORY_POINTS),G_VARIANT_TYPE("(a(udu))"),
		G_DBUS_CALL_FLAGS_NONE,2000,NULL,history_done,NULL);
}
static void battery_props(GObject *src,GAsyncResult *res,gpointer data) {
	char *path=data;
	g_autoptr(GVariant) v=g_dbus_connection_call_finish(G_DBUS_CONNECTION(src),res,NULL);
	if(v && !battery_path) {
		g_autoptr(GVariant) all=g_variant_get_child_value(v,0);
		guint32 type=0;gboolean supply=FALSE;double capacity=-1;gint32 cycles=-1;
		g_variant_lookup(all,"Type","u",&type);
		g_variant_lookup(all,"PowerSupply","b",&supply);
		if(type==UP_BATTERY && supply) {
			battery_path=g_strdup(path);
			if(g_variant_lookup(all,"Capacity","d",&capacity) && capacity>0) info.health=capacity;
			if(g_variant_lookup(all,"ChargeCycles","i",&cycles) && cycles>0) info.cycles=cycles;
			refresh_history();
			changed();
		}
	}
	g_free(path);
}
static void devices_done(GObject *src,GAsyncResult *res,gpointer unused) {
	(void)unused;
	g_autoptr(GVariant) v=g_dbus_connection_call_finish(G_DBUS_CONNECTION(src),res,NULL);
	if(!v) return;
	g_autoptr(GVariantIter) it=NULL;
	g_variant_get(v,"(ao)",&it);
	const char *path;
	while(g_variant_iter_next(it,"&o",&path))
		g_dbus_connection_call(system_bus,UPOWER,path,"org.freedesktop.DBus.Properties","GetAll",
			g_variant_new("(s)",DEVICE),G_VARIANT_TYPE("(a{sv})"),G_DBUS_CALL_FLAGS_NONE,2000,NULL,battery_props,g_strdup(path));
}
static void critical_done(GObject *src,GAsyncResult *res,gpointer unused) {
	(void)unused;
	g_autoptr(GVariant) v=g_dbus_connection_call_finish(G_DBUS_CONNECTION(src),res,NULL);
	g_clear_pointer(&critical,g_free);
	if(v) g_variant_get(v,"(s)",&critical);
	sync_info();changed();
}
static void read_display(void) {
	g_autofree char *owner=display?g_dbus_proxy_get_name_owner(display):NULL;
	if(!owner) {info.battery=POWER_NO_SERVICE;changed();return;}
	gboolean present=prop_bool(display,"IsPresent") && prop_uint(display,"Type")==UP_BATTERY;
	info.battery=present?POWER_BATTERY:POWER_NO_BATTERY;
	info.percent=CLAMP(prop_double(display,"Percentage"),0,100);
	guint state=prop_uint(display,"State");
	info.charge=state==UP_CHARGING || state==UP_PENDING_CHARGE?POWER_CHARGING:
		state==UP_FULL || (state==UP_PENDING_DISCHARGE && info.percent>=99)?POWER_FULL:POWER_DISCHARGING;
	// A pending discharge on AC (charge limit reached) is not running on battery.
	if(state==UP_PENDING_DISCHARGE) info.charge=POWER_FULL;
	info.to_empty=prop_int64(display,"TimeToEmpty");
	info.to_full=prop_int64(display,"TimeToFull");
	if(state==UP_EMPTY) info.charge=POWER_DISCHARGING;
	warn_low();
	// Keep the history current without polling: at most once a minute, on change.
	if(battery_path && g_get_monotonic_time()-history_at>60*G_USEC_PER_SEC) refresh_history();
	changed();
}
static void display_props(GDBusProxy *p,GVariant *c,GStrv inv,gpointer d) {(void)p;(void)c;(void)inv;(void)d;read_display();}
static void display_owner(GObject *o,GParamSpec *s,gpointer d) {
	(void)o;(void)s;(void)d;
	g_clear_pointer(&battery_path,g_free);
	info.history_len=0;
	read_display();
	if(system_bus) {
		g_dbus_connection_call(system_bus,UPOWER,UPOWER_PATH,UPOWER,"EnumerateDevices",NULL,G_VARIANT_TYPE("(ao)"),
			G_DBUS_CALL_FLAGS_NONE,2000,NULL,devices_done,NULL);
		g_dbus_connection_call(system_bus,UPOWER,UPOWER_PATH,UPOWER,"GetCriticalAction",NULL,G_VARIANT_TYPE("(s)"),
			G_DBUS_CALL_FLAGS_NONE,2000,NULL,critical_done,NULL);
	}
}
static void display_ready(GObject *src,GAsyncResult *res,gpointer unused) {
	(void)src;(void)unused;
	display=g_dbus_proxy_new_for_bus_finish(res,NULL);
	if(!display) {info.battery=POWER_NO_SERVICE;changed();return;}
	g_signal_connect(display,"g-properties-changed",G_CALLBACK(display_props),NULL);
	g_signal_connect(display,"notify::g-name-owner",G_CALLBACK(display_owner),NULL);
	display_owner(NULL,NULL,NULL);
}

/* ---------- profiles ---------- */
static void read_profiles(void) {
	g_autofree char *owner=profiles?g_dbus_proxy_get_name_owner(profiles):NULL;
	info.profiles=owner!=NULL;
	g_clear_pointer(&profile,g_free);g_clear_pointer(&degraded,g_free);
	info.has_performance=FALSE;
	if(owner) {
		g_autoptr(GVariant) a=prop(profiles,"ActiveProfile"),d=prop(profiles,"PerformanceDegraded"),list=prop(profiles,"Profiles");
		if(a && g_variant_is_of_type(a,G_VARIANT_TYPE_STRING)) profile=g_variant_dup_string(a,NULL);
		if(d && g_variant_is_of_type(d,G_VARIANT_TYPE_STRING) && *g_variant_get_string(d,NULL)) degraded=g_variant_dup_string(d,NULL);
		if(list && g_variant_is_of_type(list,G_VARIANT_TYPE("aa{sv}"))) {
			GVariantIter it;GVariant *entry;
			g_variant_iter_init(&it,list);
			while((entry=g_variant_iter_next_value(&it))) {
				const char *name=NULL;
				if(g_variant_lookup(entry,"Profile","&s",&name) && !g_strcmp0(name,"performance")) info.has_performance=TRUE;
				g_variant_unref(entry);
			}
		}
		if(pending_profile && !g_strcmp0(pending_profile,profile)) {
			g_clear_pointer(&pending_profile,g_free);
			g_clear_handle_id(&profile_timer,g_source_remove);
		}
	}
	sync_info();changed();
}
static void profiles_props(GDBusProxy *p,GVariant *c,GStrv inv,gpointer d) {(void)p;(void)c;(void)inv;(void)d;read_profiles();}
static void profiles_owner(GObject *o,GParamSpec *s,gpointer d) {(void)o;(void)s;(void)d;read_profiles();}
static void profiles_ready(GObject *src,GAsyncResult *res,gpointer unused);
static void connect_profiles(gboolean legacy) {
	g_dbus_proxy_new_for_bus(G_BUS_TYPE_SYSTEM,G_DBUS_PROXY_FLAGS_GET_INVALIDATED_PROPERTIES,NULL,
		legacy?"net.hadess.PowerProfiles":"org.freedesktop.UPower.PowerProfiles",
		legacy?"/net/hadess/PowerProfiles":"/org/freedesktop/UPower/PowerProfiles",
		legacy?"net.hadess.PowerProfiles":"org.freedesktop.UPower.PowerProfiles",NULL,profiles_ready,NULL);
}
static void profiles_ready(GObject *src,GAsyncResult *res,gpointer unused) {
	(void)src;(void)unused;
	GDBusProxy *p=g_dbus_proxy_new_for_bus_finish(res,NULL);
	g_autofree char *owner=p?g_dbus_proxy_get_name_owner(p):NULL;
	// Older daemons only own the net.hadess name.
	if(!owner && !profiles_tried_legacy) {
		profiles_tried_legacy=TRUE;
		if(p) g_object_unref(p);
		connect_profiles(TRUE);
		return;
	}
	profiles=p;
	if(profiles) {
		g_signal_connect(profiles,"g-properties-changed",G_CALLBACK(profiles_props),NULL);
		g_signal_connect(profiles,"notify::g-name-owner",G_CALLBACK(profiles_owner),NULL);
	}
	read_profiles();
}
static gboolean profile_expired(gpointer unused) {
	(void)unused;
	profile_timer=0;
	if(pending_profile) {
		g_clear_pointer(&pending_profile,g_free);
		g_free(profile_error);profile_error=g_strdup("Could not switch profile");
		sync_info();changed();
	}
	return G_SOURCE_REMOVE;
}
static void profile_set(GObject *src,GAsyncResult *res,gpointer unused) {
	(void)unused;
	g_autoptr(GError) e=NULL;
	g_autoptr(GVariant) v=g_dbus_connection_call_finish(G_DBUS_CONNECTION(src),res,&e);
	if(!v) {
		g_clear_pointer(&pending_profile,g_free);
		g_clear_handle_id(&profile_timer,g_source_remove);
		g_free(profile_error);
		profile_error=g_dbus_error_is_remote_error(e) && strstr(g_dbus_error_get_remote_error(e),"AccessDenied")?
			g_strdup("Not allowed to change the profile"):g_strdup("Could not switch profile");
		sync_info();changed();
	}
}
void power_set_profile(const char *name) {
	if(!profiles || !info.profiles || !name || !g_strcmp0(name,profile) || pending_profile) return;
	if(!strcmp(name,"performance") && !info.has_performance) return;
	g_clear_pointer(&profile_error,g_free);
	pending_profile=g_strdup(name);
	profile_timer=g_timeout_add_seconds(PROFILE_TIMEOUT_S,profile_expired,NULL);
	g_dbus_connection_call(g_dbus_proxy_get_connection(profiles),g_dbus_proxy_get_name(profiles),
		g_dbus_proxy_get_object_path(profiles),"org.freedesktop.DBus.Properties","Set",
		g_variant_new("(ssv)",g_dbus_proxy_get_interface_name(profiles),"ActiveProfile",g_variant_new_string(name)),
		NULL,G_DBUS_CALL_FLAGS_NONE,PROFILE_TIMEOUT_S*1000,NULL,profile_set,NULL);
	sync_info();changed();
}

/* ---------- backlight ---------- */
static int read_int(const char *dir,const char *file) {
	g_autofree char *p=g_build_filename(dir,file,NULL),*s=NULL;
	return g_file_get_contents(p,&s,NULL,NULL)?atoi(s):-1;
}
// Firmware interfaces first, then platform, then raw: the usual order of trust.
static void find_backlight(void) {
	g_clear_pointer(&backlight_dir,g_free);g_clear_pointer(&backlight_name,g_free);
	GDir *d=g_dir_open("/sys/class/backlight",0,NULL);
	if(!d) return;
	int best=99;
	for(const char *n;(n=g_dir_read_name(d));) {
		g_autofree char *dir=g_build_filename("/sys/class/backlight",n,NULL),*tp=g_build_filename(dir,"type",NULL),*type=NULL;
		g_file_get_contents(tp,&type,NULL,NULL);
		int rank=type && g_str_has_prefix(type,"firmware")?0:type && g_str_has_prefix(type,"platform")?1:2;
		if(rank<best && read_int(dir,"max_brightness")>0) {
			best=rank;
			g_free(backlight_dir);backlight_dir=g_strdup(dir);
			g_free(backlight_name);backlight_name=g_strdup(n);
		}
	}
	g_dir_close(d);
}
static void read_backlight(void) {
	if(!backlight_dir) find_backlight();
	info.backlight=backlight_dir!=NULL;
	if(backlight_dir) {
		brightness_max=read_int(backlight_dir,"max_brightness");
		int b=read_int(backlight_dir,"brightness");
		if(brightness_max>0 && b>=0) brightness_raw=b;
		if(brightness_max>0 && brightness_raw>=0)
			info.brightness_percent=(int)lround(100.*brightness_raw/brightness_max);
	}
	sync_info();
}
static void brightness_done(GObject *src,GAsyncResult *res,gpointer unused) {
	(void)unused;
	g_autoptr(GError) e=NULL;
	g_autoptr(GVariant) v=g_dbus_connection_call_finish(G_DBUS_CONNECTION(src),res,&e);
	g_clear_pointer(&backlight_error,g_free);
	if(!v) backlight_error=g_strdup(g_dbus_error_is_remote_error(e) && strstr(g_dbus_error_get_remote_error(e),"AccessDenied")?
		"Not allowed: this session does not own the display":"Could not set brightness");
	brightness_want=-1;
	read_backlight();
	changed();
}
void power_set_brightness(int percent) {
	read_backlight();
	if(!backlight_dir || !system_bus || brightness_max<=0) return;
	percent=CLAMP(percent,1,100);
	// Never 0: a dark panel with no way back is worse than a dim one.
	int raw=MAX(1,(int)lround(brightness_max*percent/100.));
	brightness_want=raw;
	info.brightness_percent=percent;
	g_dbus_connection_call(system_bus,LOGIND,"/org/freedesktop/login1/session/auto","org.freedesktop.login1.Session",
		"SetBrightness",g_variant_new("(ssu)","backlight",backlight_name,(guint32)raw),NULL,G_DBUS_CALL_FLAGS_NONE,
		2000,NULL,brightness_done,NULL);
	sync_info();changed();
}
void power_brightness_step(int step) {
	read_backlight();
	if(!backlight_dir || brightness_max<=0) return;
	int now=brightness_want>=0?(int)lround(100.*brightness_want/brightness_max):info.brightness_percent;
	// Steps land on multiples of 5 so the ladder fills whole cells.
	int next=step>0?(now/5+1)*5:(now%5?now/5*5:now-5);
	power_set_brightness(CLAMP(next,1,100));
	home_dock_power_brightness(info.brightness_percent);
}

/* ---------- Night watch ---------- */
static int minute_now(void) {
	g_autoptr(GDateTime) t=g_date_time_new_now_local();
	return g_date_time_get_hour(t)*60+g_date_time_get_minute(t);
}
static gboolean in_watch(int minute) {
	int s=info.watch_start,e=info.watch_end;
	return s==e?FALSE:s<e?minute>=s && minute<e:minute>=s || minute<e;
}
static gboolean night_tick(gpointer unused);
static void night_apply(gboolean ramp) {
	info.night_active=info.night==NIGHT_ON || (info.night==NIGHT_WATCH && in_watch(minute_now()));
	unsigned k=info.night_active?(unsigned)info.kelvin:0;
	if(info.night_available && k!=night_sent) {
		map_pointer_night_watch(k,ramp && motion?NIGHT_RAMP_MS:0);
		night_sent=k;
	}
	g_clear_handle_id(&night_timer,g_source_remove);
	// Only Watch needs the clock: check once a minute, which also survives suspend.
	if(info.night==NIGHT_WATCH) {
		g_autoptr(GDateTime) t=g_date_time_new_now_local();
		night_timer=g_timeout_add_seconds(60-g_date_time_get_second(t)%60+1,night_tick,NULL);
	}
	sync_info();changed();
}
static gboolean night_tick(gpointer unused) {
	(void)unused;
	night_timer=0;
	night_apply(TRUE);
	return G_SOURCE_REMOVE;
}
void power_night_configure(int mode,int kelvin,int start,int end) {
	info.night=CLAMP(mode,NIGHT_OFF,NIGHT_WATCH);
	info.kelvin=CLAMP(kelvin,3400,6500);
	info.watch_start=CLAMP(start,0,24*60-1);
	info.watch_end=CLAMP(end,0,24*60-1);
	night_apply(TRUE);
}
void power_night_set(int mode,int kelvin) {
	kelvin=CLAMP(kelvin,3400,6500);
	char *err=panelSaveNightWatch(mode,kelvin);
	g_clear_pointer(&night_error,g_free);
	if(err) {night_error=g_strdup(err);free(err);}
	// The setting applies for this session even when the file cannot be written.
	info.night=CLAMP(mode,NIGHT_OFF,NIGHT_WATCH);
	info.kelvin=kelvin;
	night_apply(TRUE);
}
void power_night_available(gboolean available) {
	// Available once and then withdrawn means the WM tried and the output refused.
	info.night_refused=!available && (info.night_available || info.night_refused);
	info.night_available=available;
	night_sent=1;
	night_apply(FALSE);
}
void power_set_motion(gboolean m) {motion=m;}
void power_native(gboolean native) {info.native=native;sync_info();changed();}
void power_night_retry(void) {
	if(!info.native) return;
	info.night_refused=FALSE;
	info.night_available=TRUE;
	night_sent=1;
	night_apply(FALSE);
}

/* ---------- public ---------- */
static void bus_ready(GObject *src,GAsyncResult *res,gpointer unused) {
	(void)src;(void)unused;
	system_bus=g_bus_get_finish(res,NULL);
	if(!system_bus) {info.battery=POWER_NO_SERVICE;changed();return;}
	g_dbus_proxy_new(system_bus,G_DBUS_PROXY_FLAGS_GET_INVALIDATED_PROPERTIES,NULL,UPOWER,DISPLAY_PATH,DEVICE,NULL,display_ready,NULL);
	connect_profiles(FALSE);
	read_backlight();
}
void power_watch(void (*cb)(void)) {
	on_changed=cb;
	if(system_bus || display) return;
	sync_info();
	g_bus_get(G_BUS_TYPE_SYSTEM,NULL,bus_ready,NULL);
}
const struct power_info *power_info(void) {sync_info();return &info;}
void power_refresh(void) {
	g_clear_pointer(&backlight_error,g_free);
	read_backlight();
	if(battery_path && g_get_monotonic_time()-history_at>30*G_USEC_PER_SEC) refresh_history();
	changed();
}
