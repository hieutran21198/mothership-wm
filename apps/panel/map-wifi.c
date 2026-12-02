//go:build linux && cgo && panel

#include "map-fleet.h"
#include "map-wifi.h"
#include "map-tag.h"
#include "shell-paint.h"
#include "shell-type.h"
#include "../../internal/shellpaint/paint.h"
#include "systems-wifi.h"
#include <math.h>
#include <string.h>

// Sizes are logical px at fleet scale 1. Timings are the first draft's: Wi-Fi
// time runs at RATE of the Home clock, so FLY_S .9 takes 2.6 s. The
// satellite light, the scan fade and the tag events (BARS_S, OFFLINE_S) use
// the Home clock itself. Tags are fixed logical px.
#define RATE .35
enum { MAX_NAMED=12, MAX_HIDDEN=8, MAX_PINGS=8, MAX_WAVES=5 };
#define PING_EVERY 2.4
#define PING_SPEED 360.
#define TICK_R (FLEET_MOTHERSHIP_REACH+8.)
#define OPEN_S .14
#define FADE_AFTER 30.
#define SAVED_DIM .55
#define SHOW_IN .3
#define SHOW_OUT .5
#define MORPH_S .45
#define FLY_S .9
#define ORBIT_S 1.2
#define DOCK_S .6
#define UNLINK_S .25
#define FAIL_S .45
#define SHAKE_S .45
#define CATCH_UP 3.
#define RELAY_R 9.
#define RELAY_REACH 34.
#define WAVE_S .8
#define CORE_S .35
#define SAMPLE_S .25
#define MOTHER_GAP 22.
#define FAIL_DRIFT 18.
#define RULER_PEAK 24.
#define BARS_S .25
#define OFFLINE_S .3
#define SSID_MAX 150.
#define LOCK_LEAD 12.
#define SMALL_BARS_WIDTH 24.

// Map phase of a connection: the satellite flies out (associating), orbits
// (authenticating), the beacon grows (getting address) and the satellite
// docks while the link draws back (ACTIVATED); then the link fades. A failed
// attempt lets the satellite drift off. Phases play in order.
enum phase { P_NONE, P_FLY, P_ORBIT, P_GROW, P_DOCK, P_UNLINK, P_FAIL };
enum condition { NET_FULL, NET_PORTAL, NET_DARK };

struct net {
	char *key,*ssid;
	gboolean named,secured,saved,connected,listed,found,revealed,placed,seen;
	gboolean auth_seen,wrong,sat_shown,avg_set;
	int strength,channel,aps,rank;
	double band;
	enum wifi_stage stage,reached;
	double u,v,shown,morph,flash,shake;
	double text_w,count_w;  // SSID (ellipsized) and ×N compartment widths
	int bars,bars_from;     // signal bars and the level they step from
	double bars_t,offline;  // bar step 0..1; no internet 0..1 on the relay
	enum phase phase;
	double pt,orbit,sdx,sdy; // phase time; orbit angle; satellite offset from the beacon
	double wave_age[MAX_WAVES],wave_k[MAX_WAVES];
	guint waves;
	double core,avg,since,level;
};

static GPtrArray *nets;
static GHashTable *spots; // key -> double[2], a beacon's spot for the session
static double clock_s,presence,next_ping,fade_left=-1,ruler_level;
static double pings[MAX_PINGS],ping_prev[MAX_PINGS];
static guint ping_count;
static gboolean radio_on,nm_scanning,scan_on,primed;
static enum wifi_connectivity connectivity;
static char *selected;
static guint64 bytes_last;
static gint64 bytes_at;
static gboolean bytes_ok;
static double kb_rate; // KB/s through the Wi-Fi interface
static PangoFontDescription *font_small;

static void net_free(gpointer p) {
	struct net *n=p;
	g_free(n->key);g_free(n->ssid);g_free(n);
}
static double kscale(const struct map_devices_scene *s) {return MAX(.6,s->scale);}
static double ease_out(double t) {t=CLAMP(t,0,1);return 1-pow(1-t,3);}
static double ease_in_out(double t) {t=CLAMP(t,0,1);return t<.5?4*t*t*t:1-pow(-2*t+2,3)/2;}
static double gap(struct map_devices_rect a,struct map_devices_rect b) {
	return MAX(MAX(b.x-(a.x+a.width),a.x-(b.x+b.width)),MAX(b.y-(a.y+a.height),a.y-(b.y+b.height)));
}
static struct map_devices_rect join(struct map_devices_rect a,struct map_devices_rect b) {
	if(a.width<=0 || a.height<=0) return b;
	if(b.width<=0 || b.height<=0) return a;
	double l=MIN(a.x,b.x),t=MIN(a.y,b.y);
	return (struct map_devices_rect){l,t,MAX(a.x+a.width,b.x+b.width)-l,MAX(a.y+a.height,b.y+b.height)-t};
}
static struct map_devices_rect around(double x,double y,double r) {
	return (struct map_devices_rect){x-r,y-r,2*r,2*r};
}

static enum condition condition_of(void) {
	if(connectivity==WIFI_NET_PORTAL) return NET_PORTAL;
	if(connectivity==WIFI_NET_NONE || connectivity==WIFI_NET_LIMITED) return NET_DARK;
	return NET_FULL; // Unknown claims nothing.
}
static double plain_r(const struct net *n) {return n->named?5.5+2.5*n->strength/100.:3.5;}
static gboolean relay(const struct net *n) {return n->connected || n->morph>.5;}
static gboolean connecting(const struct net *n) {return n->phase>=P_FLY && n->phase<=P_GROW;}
// Connected and past the connect animation: the relay beacon reacts to traffic.
static gboolean live(const struct net *n) {return n->connected && !connecting(n);}
static gboolean authing(const struct net *n) {
	return n->phase==P_ORBIT || (n->phase==P_NONE && n->stage==WIFI_STAGE_AUTHENTICATING);
}
static gboolean scan_shows(const struct net *n) {
	return n->found && n->revealed && (scan_on || (!n->saved && fade_left>0));
}

static int bars_of(int s) {return s>=70?4:s>=50?3:s>=30?2:1;}
// No internet on the connected network (LIMITED, NONE or a portal).
static double offline_want(const struct net *n) {return live(n) && condition_of()!=NET_FULL?1:0;}
static void net_pos(const struct net *n,const struct map_devices_scene *s,double *x,double *y) {
	*x=s->area.x+n->u*s->area.width;
	*y=s->area.y+n->v*s->area.height;
}
// The diamond's painted reach: the beacon, or the relay beacon as it grows.
static double diamond_r(const struct net *n,double k) {
	double m=ease_out(n->morph);
	return plain_r(n)*k*(1-m)+RELAY_R*k*m;
}
// The green glass tag sits MAP_TAG_GAP right of the diamond, centred on it:
// lock lead, SSID, ×N and the signal bars, and on the relay a "!" while
// the internet is lost.
static double tag_height(const struct net *n) {return relay(n)?MAP_TAG_HEIGHT:MAP_TAG_SMALL_HEIGHT;}
static double tag_w(const struct net *n) {
	double bars=relay(n)?MAP_TAG_BARS_WIDTH:SMALL_BARS_WIDTH;
	double mark=n->offline>0?MAP_TAG_MARK_WIDTH*ease_out(n->offline):0;
	return 2*MAP_TAG_PAD+(n->secured?LOCK_LEAD:0)+n->text_w+n->count_w+bars+mark;
}
static struct map_devices_rect tag_box(const struct net *n,double x,double y,double k) {
	if(!n->named || !n->ssid) return (struct map_devices_rect){0};
	double h=tag_height(n);
	return (struct map_devices_rect){x+diamond_r(n,k)+MAP_TAG_GAP-1,y-h/2-1,tag_w(n)+2,h+2};
}
static void measure_tag(struct net *n) {
	PangoLayout *l=map_tag_name_layout(NULL,n->ssid,SSID_MAX);
	n->text_w=map_tag_width(l,0,NULL,0)-2*MAP_TAG_PAD;
	g_object_unref(l);
	n->count_w=0;
	if(n->aps>1) {
		char count[16];g_snprintf(count,sizeof count,"×%d",n->aps);
		l=map_tag_name_layout(NULL,count,0);
		n->count_w=map_tag_width(l,0,NULL,0)-2*MAP_TAG_PAD+12;
		g_object_unref(l);
	}
}
// The painted box: the diamond (or the relay beacon's ring reach) and its tag.
static struct map_devices_rect net_box(const struct net *n,double x,double y,double k) {
	double z=relay(n)?(RELAY_REACH+4)*k:(plain_r(n)+9)*k;
	struct map_devices_rect body=around(x,y,z),tag=tag_box(n,x,y,k);
	return n->named?join(body,tag):body;
}
static struct net *find(const char *key) {
	for(guint i=0;nets && i<nets->len;i++) {
		struct net *n=g_ptr_array_index(nets,i);
		if(g_str_equal(n->key,key)) return n;
	}
	return NULL;
}
static double want_level(const struct net *n) {
	if(!radio_on || !n->listed) return 0;
	if(n->connected || n->stage!=WIFI_STAGE_NONE || n->phase!=P_NONE ||
			(!n->saved && selected && g_str_equal(selected,n->key))) return 1;
	if(scan_shows(n)) return 1;
	// Saved networks are selectable as soon as the scan lists them.
	return n->saved && n->found && scan_on?SAVED_DIM:0;
}
static double morph_target(const struct net *n) {
	if(n->phase==P_FLY || n->phase==P_ORBIT || n->phase==P_FAIL) return 0;
	if(n->phase==P_GROW || n->phase==P_DOCK) return 1;
	return (n->connected && n->stage!=WIFI_STAGE_DISCONNECTING) || n->stage==WIFI_STAGE_ADDRESS?1:0;
}
static double ruler_want(void) {
	if(!radio_on) return 0;
	if(scan_on) return 1;
	for(guint i=0;fade_left>0 && i<nets->len;i++) {
		const struct net *n=g_ptr_array_index(nets,i);
		if(n->listed && scan_shows(n) && !n->connected) return 1;
	}
	return 0;
}
static double traffic_level(void) {return CLAMP(log10(kb_rate+1)/4.7,0,1);}
static gboolean sampling(void) {
	if(condition_of()!=NET_FULL) return FALSE;
	for(guint i=0;nets && i<nets->len;i++) if(live(g_ptr_array_index(nets,i))) return TRUE;
	return FALSE;
}

static struct net *enter(const char *key,gboolean named) {
	struct net *n=g_new0(struct net,1);
	n->key=g_strdup(key);
	n->named=named;
	guint h=g_str_hash(key);
	n->orbit=(h/1000%628)/100.;
	n->bars_t=1;
	g_ptr_array_add(nets,n);
	return n;
}
static void update(struct net *n,const struct wifi_network *w,gboolean motion) {
	gboolean animate=motion && primed;
	gboolean remeasure=g_strcmp0(n->ssid,w->ssid) || n->aps!=w->ap_count;
	if(g_strcmp0(n->ssid,w->ssid)) {g_free(n->ssid);n->ssid=g_strdup(w->ssid);}
	n->secured=w->security!=WIFI_OPEN && w->security!=WIFI_OWE;
	n->saved=w->saved;
	// A new signal level steps the bars.
	int bars=bars_of(w->strength);
	if(!n->seen) {n->bars=n->bars_from=bars;n->bars_t=1;}
	else if(bars!=n->bars) {
		n->bars_from=n->bars_t<1?n->bars_from:n->bars;n->bars=bars;
		n->bars_t=animate && n->shown>.01?0:1;
	}
	n->strength=w->strength;n->channel=w->channel;n->band=w->band;n->aps=w->ap_count;
	if(remeasure || n->text_w<=0) measure_tag(n);
	n->listed=TRUE;
	gboolean wrong=w->error && g_str_has_prefix(w->error,"Wrong password");
	enum wifi_stage st=w->stage;
	if(st==WIFI_STAGE_ASSOCIATING || st==WIFI_STAGE_AUTHENTICATING || st==WIFI_STAGE_ADDRESS) {
		if(!connecting(n)) {
			n->auth_seen=FALSE;n->reached=st;n->sat_shown=FALSE;
			n->phase=animate?P_FLY:P_NONE;n->pt=0;
		}
		if(st>n->reached) n->reached=st;
		if(st==WIFI_STAGE_AUTHENTICATING) n->auth_seen=TRUE;
	} else if(st==WIFI_STAGE_CONNECTED) {
		if(connecting(n)) n->reached=WIFI_STAGE_CONNECTED;
		// NetworkManager got there between two reports: play it all, catching up.
		else if(!n->connected && n->phase==P_NONE && animate && n->seen) {
			n->auth_seen=FALSE;n->reached=WIFI_STAGE_CONNECTED;n->sat_shown=FALSE;
			n->phase=P_FLY;n->pt=0;
		}
	} else if(connecting(n)) {
		// The attempt ended without ACTIVATED: the satellite drifts off.
		n->phase=animate && n->sat_shown?P_FAIL:P_NONE;n->pt=0;
	} else if(n->phase==P_DOCK && !w->connected) n->phase=P_NONE;
	if(wrong && !n->wrong && animate) n->shake=1;
	n->wrong=wrong;
	n->stage=st;
	n->connected=w->connected;
	n->seen=TRUE;
}
static gint by_rank(gconstpointer a,gconstpointer b) {
	const struct net *x=*(struct net *const *)a,*y=*(struct net *const *)b;
	return (x->rank>y->rank)-(x->rank<y->rank);
}

void map_wifi_sync(gboolean motion) {
	if(!nets) {
		nets=g_ptr_array_new_with_free_func(net_free);
		spots=g_hash_table_new_full(g_str_hash,g_str_equal,g_free,g_free);
	}
	enum wifi_state state=wifi_state();
	radio_on=state==WIFI_ON;
	connectivity=wifi_connectivity();
	gboolean was=nm_scanning;
	nm_scanning=radio_on && wifi_scanning();
	if(nm_scanning && !was) {
		// A new scan: every network waits for a ring again.
		scan_on=TRUE;next_ping=clock_s;fade_left=-1;
		for(guint i=0;i<nets->len;i++) {
			struct net *n=g_ptr_array_index(nets,i);
			n->found=n->revealed=FALSE;
		}
	}
	if(!radio_on) scan_on=FALSE;
	for(guint i=0;i<nets->len;i++) {
		struct net *n=g_ptr_array_index(nets,i);
		n->listed=FALSE;n->rank=1000+i;
	}
	int hidden=0;
	GPtrArray *list=radio_on?wifi_networks(&hidden):NULL;
	// Connected first, then saved, then by signal.
	for(guint i=0,named=0;list && i<list->len && named<MAX_NAMED;i++) {
		const struct wifi_network *w=g_ptr_array_index(list,i);
		struct net *n=find(w->key);
		if(!n) n=enter(w->key,TRUE);
		update(n,w,motion);
		n->rank=named++;
	}
	for(int i=0;i<MIN(hidden,MAX_HIDDEN);i++) {
		char key[24];
		g_snprintf(key,sizeof key,"hidden:%d",i);
		struct net *n=find(key);
		if(!n) n=enter(key,FALSE);
		n->listed=TRUE;n->rank=100+i;n->strength=30;
	}
	for(guint i=0;i<nets->len;i++) {
		struct net *n=g_ptr_array_index(nets,i);
		if(scan_on && n->listed && !n->found) {n->found=TRUE;n->revealed=!motion;}
		// Out of reach or off: whatever it was doing ends; it fades.
		if(!n->listed && n->named) {
			if(n->phase>=P_FLY && n->phase<=P_DOCK) n->phase=P_NONE;
			n->connected=FALSE;n->stage=WIFI_STAGE_NONE;
		}
	}
	g_ptr_array_sort(nets,by_rank);
	if(state!=WIFI_LOADING && !primed) {
		// The first report lands at once, like Bluetooth planets at startup.
		primed=TRUE;
		for(guint i=0;i<nets->len;i++) {
			struct net *n=g_ptr_array_index(nets,i);
			n->shown=want_level(n);n->morph=morph_target(n);n->offline=offline_want(n);
		}
	}
	if(!motion) map_wifi_settle();
}

void map_wifi_select(const char *key) {
	if(g_strcmp0(selected,key)==0) return;
	g_free(selected);
	selected=g_strdup(key);
}

static double reach(const struct map_devices_scene *s) {
	double m=0;
	for(int i=0;i<4;i++) {
		double x=s->area.x+(i&1?s->area.width:0),y=s->area.y+(i&2?s->area.height:0);
		m=MAX(m,hypot(x-s->mx,y-s->my));
	}
	return m;
}

// Best of random candidates, clear of the scene, Mothership, the ruler and
// the other beacons. A beacon returns to its spot while that is free.
static double room_at(const struct net *n,const struct map_wifi_scene *ws,double u,double v,double k) {
	const struct map_devices_scene *s=&ws->map;
	double x=s->area.x+u*s->area.width,y=s->area.y+v*s->area.height;
	struct map_devices_rect me=net_box(n,x,y,k);
	double room=120;
	room=MIN(room,gap(me,around(s->mx,s->my,30*k)));
	for(guint i=0;i<s->avoid_count;i++) room=MIN(room,gap(me,s->avoid[i]));
	if(ws->ruler.height>0) room=MIN(room,gap(me,ws->ruler));
	for(guint i=0;i<nets->len;i++) {
		const struct net *o=g_ptr_array_index(nets,i);
		if(o==n || !o->placed || (!o->listed && o->shown<=0)) continue;
		double ox,oy;net_pos(o,s,&ox,&oy);
		room=MIN(room,gap(me,net_box(o,ox,oy,k)));
	}
	return room;
}
static void place_one(struct net *n,const struct map_wifi_scene *ws) {
	const struct map_devices_scene *s=&ws->map;
	double k=kscale(s);
	const double *spot=g_hash_table_lookup(spots,n->key);
	if(spot && room_at(n,ws,spot[0],spot[1],k)>=6) {n->u=spot[0];n->v=spot[1];}
	else {
		struct map_devices_rect box=net_box(n,0,0,k);
		double w=MAX(1,s->area.width),h=MAX(1,s->area.height);
		double u0=CLAMP(-box.x/w,0,.5),u1=CLAMP(1-(box.x+box.width)/w,.5,1);
		double v0=CLAMP(-box.y/h,0,.5),v1=CLAMP(1-(box.y+box.height)/h,.5,1);
		double best=-1e9;
		for(int c=0;c<60;c++) {
			double u=g_random_double_range(u0,u1),v=g_random_double_range(v0,v1);
			double room=room_at(n,ws,u,v,k);
			if(room>best) {best=room;n->u=u;n->v=v;}
			if(room>=60) break;
		}
		double *keep=g_new(double,2);keep[0]=n->u;keep[1]=n->v;
		g_hash_table_replace(spots,g_strdup(n->key),keep);
	}
	n->placed=TRUE;
}
void map_wifi_place(const struct map_wifi_scene *scene) {
	for(guint i=0;nets && i<nets->len;i++) {
		struct net *n=g_ptr_array_index(nets,i);
		if(!n->placed && n->listed) place_one(n,scene);
	}
}

// The satellite: on its curved course from Mothership, in its tilted orbit
// round the beacon, or docking into it.
struct sat { double x,y,dock,q,x0,y0,cx,cy; gboolean front,fly; };
static double aim_r(const struct net *n,double k) {
	gboolean big=n->connected || n->morph>.5 || n->phase==P_GROW;
	return big?MAX(RELAY_R*k*(.6+.4*ease_out(n->morph)),8*k):plain_r(n)*k;
}
static struct sat sat_pos(const struct net *n,const struct map_devices_scene *s,double k) {
	double ax,ay;net_pos(n,s,&ax,&ay);
	double rx=aim_r(n,k)+13*k,ry=rx*.42,tilt=-.3;
	double ex=cos(n->orbit)*rx,ey=sin(n->orbit)*ry;
	struct sat o={ax+ex*cos(tilt)-ey*sin(tilt),ay+ex*sin(tilt)+ey*cos(tilt),0,0,0,0,0,0,sin(n->orbit)>0,FALSE};
	if(n->phase==P_FLY) {
		double q=ease_in_out(n->pt/FLY_S),mx=(s->mx+o.x)/2,my=(s->my+o.y)/2,dx=o.x-s->mx,dy=o.y-s->my;
		double cx=mx-dy*.25,cy=my+dx*.25,u=1-q;
		return (struct sat){u*u*s->mx+2*u*q*cx+q*q*o.x,u*u*s->my+2*u*q*cy+q*q*o.y,0,q,s->mx,s->my,cx,cy,TRUE,TRUE};
	}
	if(n->phase==P_DOCK) {
		double q=ease_in_out(n->pt/DOCK_S);
		o.x+=(ax-o.x)*q;o.y+=(ay-o.y)*q;o.front=TRUE;o.dock=q;
	}
	return o;
}

static void sample(void) {
	gint64 now=g_get_monotonic_time();
	if(bytes_at && now-bytes_at<SAMPLE_S*1e6) return;
	guint64 rx=0,tx=0;
	gboolean ok=wifi_bytes(&rx,&tx);
	// After a pause, only take a new baseline.
	if(!ok) kb_rate=0;
	else if(bytes_ok && now-bytes_at<=1000000 && rx+tx>=bytes_last)
		kb_rate=(rx+tx-bytes_last)/1000./((now-bytes_at)/1e6);
	bytes_ok=ok;bytes_last=rx+tx;bytes_at=now;
}

// Burst rings: a burst is the byte rate jumping well above its recent
// average, like a kick in music; steady heavy traffic sends a soft ring.
static void relay_step(struct net *n,double kk) {
	if(!live(n) || condition_of()!=NET_FULL) {n->waves=0;n->core=0;n->avg_set=FALSE;n->level=0;return;}
	double e=log10(kb_rate+1),lvl=traffic_level();
	if(!n->avg_set) {n->avg=e;n->avg_set=TRUE;n->since=9;n->level=lvl;}
	n->since+=kk;
	double wave=-1;
	if(e>n->avg+.5 && n->since>.25) {wave=CLAMP((e-n->avg)/2,.35,1);n->core=1;}
	else if(lvl>.6 && n->since>1.2) {wave=.35+.25*lvl;n->core=.6;}
	if(wave>=0) {
		if(n->waves==MAX_WAVES) {
			memmove(n->wave_age,n->wave_age+1,(MAX_WAVES-1)*sizeof(double));
			memmove(n->wave_k,n->wave_k+1,(MAX_WAVES-1)*sizeof(double));
			n->waves--;
		}
		n->wave_age[n->waves]=0;n->wave_k[n->waves++]=wave;
		n->since=0;
	}
	n->avg+=(e-n->avg)*MIN(1,kk/2);
	guint kept=0;
	for(guint i=0;i<n->waves;i++) {
		double age=n->wave_age[i]+kk/WAVE_S;
		if(age<1) {n->wave_age[kept]=age;n->wave_k[kept++]=n->wave_k[i];}
	}
	n->waves=kept;
	n->core=MAX(0,n->core-kk/CORE_S);
	n->level+=(lvl-n->level)*MIN(1,kk/.6);
}

static int stage_rank(enum wifi_stage st) {
	switch(st) {
	case WIFI_STAGE_AUTHENTICATING: return 2;
	case WIFI_STAGE_ADDRESS: return 3;
	case WIFI_STAGE_CONNECTED: return 4;
	default: return 1;
	}
}
static void phase_step(struct net *n,double kk,double *speed) {
	*speed=1;
	if(n->phase>=P_FLY && n->phase<=P_DOCK) {
		int cur=n->phase==P_FLY?1:n->phase==P_ORBIT?2:n->phase==P_GROW?3:4,target=stage_rank(n->reached);
		// NetworkManager is ahead: the remaining phases catch up.
		if(target>cur) *speed=CATCH_UP;
		n->pt+=kk**speed;
		switch(n->phase) {
		case P_FLY:
			if(n->pt>=FLY_S && target>1) {n->phase=n->auth_seen?P_ORBIT:P_GROW;n->pt=0;}
			break;
		case P_ORBIT:
			if(n->pt>=ORBIT_S && target>2) {n->phase=P_GROW;n->pt=0;}
			break;
		case P_GROW:
			if(n->pt>=MORPH_S && target>3) {n->phase=P_DOCK;n->pt=0;}
			break;
		default:
			if(n->pt>=DOCK_S) {n->phase=P_UNLINK;n->pt=0;}
		}
	} else if(n->phase==P_UNLINK || n->phase==P_FAIL) {
		n->pt+=kk;
		if(n->pt>=(n->phase==P_UNLINK?UNLINK_S:FAIL_S)) {n->phase=P_NONE;n->pt=0;}
	}
}

void map_wifi_step(double dt,const struct map_wifi_scene *ws) {
	if(!nets) return;
	const struct map_devices_scene *s=&ws->map;
	double k=kscale(s),kk=dt*RATE;
	clock_s+=dt;
	if(fade_left>0) fade_left=MAX(0,fade_left-dt);
	if(sampling()) sample();
	else {bytes_at=0;bytes_ok=FALSE;kb_rate=0;}
	presence=scan_on?MIN(1,presence+kk/OPEN_S):MAX(0,presence-kk/OPEN_S);
	// Rings already out keep travelling after the scan ends.
	double far=reach(s);
	guint kept=0;
	for(guint i=0;i<ping_count;i++) {
		ping_prev[i]=pings[i];
		pings[i]+=PING_SPEED*k*kk;
		if(pings[i]<far) {ping_prev[kept]=ping_prev[i];pings[kept++]=pings[i];}
	}
	ping_count=kept;
	if(scan_on && nm_scanning) {
		if(clock_s>=next_ping && ping_count<MAX_PINGS) {
			ping_prev[ping_count]=0;pings[ping_count++]=0;
			next_ping=clock_s+PING_EVERY/RATE;
		}
	} else if(scan_on) {
		// NetworkManager is done: one ring stays out until every network it
		// found has been reached.
		gboolean waiting=FALSE;
		for(guint i=0;i<nets->len;i++) {
			const struct net *n=g_ptr_array_index(nets,i);
			waiting|=n->listed && n->found && !n->revealed;
		}
		if(!waiting) {scan_on=FALSE;fade_left=FADE_AFTER;}
		else if(!ping_count) {ping_prev[0]=0;pings[0]=0;ping_count=1;}
	}
	double rw=ruler_want();
	ruler_level=ruler_level<rw?MIN(rw,ruler_level+kk/SHOW_IN):MAX(rw,ruler_level-kk/SHOW_OUT);
	for(guint i=nets->len;i-->0;) {
		struct net *n=g_ptr_array_index(nets,i);
		if(scan_on && n->found && !n->revealed && n->placed) {
			double x,y;net_pos(n,s,&x,&y);
			double d=hypot(x-s->mx,y-s->my);
			for(guint p=0;p<ping_count;p++) if(ping_prev[p]<d && pings[p]>=d) {n->revealed=TRUE;n->flash=1;}
		}
		double want=want_level(n);
		n->shown=n->shown<want?MIN(want,n->shown+kk/SHOW_IN):MAX(want,n->shown-kk/SHOW_OUT);
		n->flash*=exp(-dt*5);
		n->shake=MAX(0,n->shake-kk/SHAKE_S);
		if(n->bars_t<1) n->bars_t=MIN(1,n->bars_t+dt/BARS_S);
		double off=offline_want(n);
		n->offline=n->offline<off?MIN(off,n->offline+dt/OFFLINE_S):MAX(off,n->offline-dt/OFFLINE_S);
		n->orbit=fmod(n->orbit+kk*2*G_PI/ORBIT_S,2*G_PI);
		double speed;
		phase_step(n,kk,&speed);
		double mt=morph_target(n);
		n->morph=n->morph<mt?MIN(mt,n->morph+kk*speed/MORPH_S):MAX(mt,n->morph-kk*speed/MORPH_S);
		if(n->placed && n->phase>=P_FLY && n->phase<=P_DOCK) {
			double x,y;net_pos(n,s,&x,&y);
			struct sat p=sat_pos(n,s,k);
			n->sdx=p.x-x;n->sdy=p.y-y;n->sat_shown=TRUE;
		}
		relay_step(n,kk);
		if(!n->listed && n->shown<=0 && n->phase==P_NONE) g_ptr_array_remove_index(nets,i);
	}
}

void map_wifi_settle(void) {
	presence=scan_on?1:0;
	ping_count=0;
	// Without rings every network found is shown at once.
	if(scan_on && !nm_scanning) {scan_on=FALSE;fade_left=FADE_AFTER;}
	for(guint i=nets?nets->len:0;i-->0;) {
		struct net *n=g_ptr_array_index(nets,i);
		if(n->found) n->revealed=TRUE;
		n->phase=P_NONE;n->pt=0;
		n->shown=want_level(n);
		n->morph=morph_target(n);
		n->flash=n->shake=0;
		n->bars_t=1;n->offline=offline_want(n);
		n->waves=0;n->core=0;n->avg_set=FALSE;
		n->level=live(n) && condition_of()==NET_FULL?traffic_level():0;
		if(!n->listed && n->shown<=0) g_ptr_array_remove_index(nets,i);
	}
	if(nets) ruler_level=ruler_want();
}

double map_wifi_fade_left(void) {return fade_left>0?fade_left:-1;}
void map_wifi_expire(void) {if(fade_left>0) fade_left=0;}

gboolean map_wifi_visible(void) {
	if(scan_on || presence>0 || ping_count || ruler_level>0) return TRUE;
	for(guint i=0;nets && i<nets->len;i++) if(((struct net *)g_ptr_array_index(nets,i))->shown>0) return TRUE;
	return FALSE;
}

gboolean map_wifi_animating(void) {
	if(!nets) return FALSE;
	if(scan_on || presence>0 || ping_count || fabs(ruler_level-ruler_want())>.001) return TRUE;
	for(guint i=0;i<nets->len;i++) {
		const struct net *n=g_ptr_array_index(nets,i);
		if(fabs(n->shown-want_level(n))>.001 || n->flash>.02 || n->shake>0 || n->phase!=P_NONE ||
				fabs(n->morph-morph_target(n))>.001 || n->waves || n->core>.001 ||
				n->bars_t<1 || fabs(n->offline-offline_want(n))>.001) return TRUE;
	}
	return FALSE;
}

double map_wifi_wake(void) {
	double best=-1;
	if(sampling()) {
		double due=bytes_at?MAX(0,SAMPLE_S-(g_get_monotonic_time()-bytes_at)/1e6):0;
		if(best<0 || due<best) best=due;
	}
	if(fade_left>0 && (best<0 || fade_left<best)) best=fade_left;
	return best;
}

guint map_wifi_avoid(const struct map_wifi_scene *ws,struct map_devices_rect *out,guint max) {
	guint n=0;
	double k=kscale(&ws->map);
	for(guint i=0;nets && i<nets->len && n<max;i++) {
		const struct net *d=g_ptr_array_index(nets,i);
		if(!d->placed || d->shown<=.01) continue;
		double x,y;net_pos(d,&ws->map,&x,&y);
		out[n++]=net_box(d,x,y,k);
	}
	return n;
}

static gboolean target_available(const struct net *n) {
	return n && n->named && n->listed && n->placed && (!n->saved || want_level(n)>0);
}

gboolean map_wifi_target_available(const char *key) {
	return key && target_available(find(key));
}

static gboolean selectable(const struct net *n) {
	return target_available(n) && n->shown>=.5;
}
gboolean map_wifi_hit(const struct map_wifi_scene *ws,double px,double py,const char **key) {
	double k=kscale(&ws->map);
	for(guint i=nets?nets->len:0;i-->0;) {
		const struct net *n=g_ptr_array_index(nets,i);
		if(!selectable(n)) continue;
		double x,y;net_pos(n,&ws->map,&x,&y);
		double r=(relay(n)?RELAY_R:plain_r(n))*k+6*k;
		struct map_devices_rect tag=tag_box(n,x,y,k);
		if((fabs(px-x)<=r && fabs(py-y)<=r) ||
				(px>=tag.x && px<=tag.x+tag.width && py>=tag.y && py<=tag.y+tag.height)) {
			*key=n->key;
			return TRUE;
		}
	}
	return FALSE;
}

const char *map_wifi_next(const char *after,gboolean reverse) {
	gboolean take_next=after==NULL;
	for(guint i=0;nets && i<nets->len;i++) {
		const struct net *n=g_ptr_array_index(nets,reverse?nets->len-i-1:i);
		if(!selectable(n)) continue;
		if(take_next) return n->key;
		if(g_str_equal(n->key,after)) take_next=TRUE;
	}
	return NULL;
}

gboolean map_wifi_beacon(const struct map_wifi_scene *ws,const char *key,
		struct map_devices_rect *footprint,struct map_devices_rect *focus) {
	struct net *n=key && nets?find(key):NULL;
	if(!target_available(n)) return FALSE;
	double x,y,k=kscale(&ws->map);
	net_pos(n,&ws->map,&x,&y);
	*footprint=net_box(n,x,y,k);
	*focus=around(x,y,(relay(n)?RELAY_R:plain_r(n))*k+6*k);
	return TRUE;
}

guint map_wifi_rings(const struct map_wifi_scene *ws,gboolean motion,struct map_devices_ring *out,guint max) {
	double far=reach(&ws->map);
	if(far<=0) return 0;
	guint n=0;
	if(!motion) {
		// Motion Off: three still rings while the scan runs.
		static const double at[3]={.22,.5,.78};
		for(int i=0;scan_on && i<3 && n<max;i++,n++) out[n]=(struct map_devices_ring){far*at[i],.55*pow(1-at[i],1.3)};
		return n;
	}
	for(guint i=0;i<ping_count && n<max;i++) {
		double a=.55*pow(1-pings[i]/far,1.3);
		if(a>.01) out[n++]=(struct map_devices_ring){pings[i],a};
	}
	return n;
}

/* ---- paint ---- */
// Wi-Fi green is the pack's ok role: main, bright, dim and a pale ink.
// Warnings stay amber.
#define WC shell.ok
#define WB shell_mix(shell.ok,SHELL_WHITE,.65)
#define WZ shell_mix(shell.ok,shell.well,.2)
#define WP shell_mix(shell.ok,SHELL_WHITE,.55)
#define AMBER shell.accent
static void rgba(cairo_t *cr,unsigned rgb,double a) {
	cairo_set_source_rgba(cr,(rgb>>16&255)/255.,(rgb>>8&255)/255.,(rgb&255)/255.,a);
}
static void diamond(cairo_t *cr,double x,double y,double r) {
	cairo_move_to(cr,x,y-r);cairo_line_to(cr,x+r,y);cairo_line_to(cr,x,y+r);cairo_line_to(cr,x-r,y);cairo_close_path(cr);
}

// Transponder ticks: four still short arcs, a little wider than Bluetooth's
// and set between them, and a flash ring as each ping leaves.
static void draw_ticks(cairo_t *cr,const struct map_devices_scene *s,gboolean motion,double k) {
	if(presence<=0) return;
	double x=s->mx,y=s->my,a0=G_PI/4,scale=s->mothership_scale,R=TICK_R*scale;
	cairo_save(cr);
	cairo_push_group(cr);
	for(int i=0;i<4;i++) {
		double a=a0+i*G_PI/2;
		cairo_new_sub_path(cr);cairo_arc(cr,x,y,R,a-.22,a+.22);
	}
	rgba(cr,WB,.85);cairo_set_line_width(cr,1.3*scale);cairo_set_line_cap(cr,CAIRO_LINE_CAP_ROUND);cairo_stroke(cr);
	for(guint i=0;motion && i<ping_count;i++) {
		if(pings[i]>=34*k) continue;
		cairo_new_sub_path(cr);cairo_arc(cr,x,y,R+(pings[i]/k)*.3*scale,0,2*G_PI);
		rgba(cr,WB,.8*(1-pings[i]/(34*k)));cairo_set_line_width(cr,1.4*scale);cairo_stroke(cr);
	}
	cairo_pop_group_to_source(cr);
	cairo_paint_with_alpha(cr,CLAMP(presence*1.4,0,1));
	cairo_restore(cr);
}

static PangoLayout *text_layout(cairo_t *cr,PangoFontDescription *f,const char *text,int *w,int *h) {
	PangoLayout *l=pango_cairo_create_layout(cr);
	pango_layout_set_font_description(l,f);
	pango_layout_set_text(l,text,-1);
	pango_layout_get_pixel_size(l,w,h);
	return l;
}
static void fonts(void) {
	if(!font_small) font_small=shell_font_description(shell_font_family(),9,PANGO_WEIGHT_NORMAL);
}

// Channel ruler: the 2.4, 5 and 6 GHz bands along the bottom edge, one peak
// per visible network at its channel, its height by signal.
static const struct { double band,f0,f1,lo,hi;const char *label; } bands[3]={
	{2.4,0,.232,-1,15,"2.4"},{5,.262,.706,30,170,"5"},{6,.736,1,-3,237,"6 GHz"}
};
static void draw_ruler(cairo_t *cr,const struct map_wifi_scene *ws) {
	struct map_devices_rect R=ws->ruler;
	if(ruler_level<=.01 || R.height<=0) return;
	fonts();
	double y=R.y+R.height-16;
	cairo_save(cr);
	cairo_push_group(cr);
	cairo_set_line_width(cr,1);
	for(int b=0;b<3;b++) {
		double x0=R.x+R.width*bands[b].f0,x1=R.x+R.width*bands[b].f1;
		cairo_move_to(cr,x0,y+.5);cairo_line_to(cr,x1,y+.5);
		for(int i=0;i<=12;i++) {double x=round(x0+(x1-x0)*i/12)+.5;cairo_move_to(cr,x,y);cairo_line_to(cr,x,y+3);}
		shell_ink(cr,shell.edge,.6);cairo_stroke(cr);
		int w,h;
		PangoLayout *l=text_layout(cr,font_small,bands[b].label,&w,&h);
		shell_ink(cr,shell_mix(shell.header_ink,shell.edge,.45),.75);
		cairo_move_to(cr,x0,y+5);pango_cairo_show_layout(cr,l);
		g_object_unref(l);
	}
	for(guint i=0;i<nets->len;i++) {
		const struct net *n=g_ptr_array_index(nets,i);
		if(n->shown<=.01 || !n->named || n->channel<=0) continue;
		int b=n->band<3?0:n->band<5.9?1:2;
		double x0=R.x+R.width*bands[b].f0,x1=R.x+R.width*bands[b].f1;
		double x=CLAMP(x0+(x1-x0)*(n->channel-bands[b].lo)/(bands[b].hi-bands[b].lo),x0,x1);
		double hgt=RULER_PEAK*n->strength/100.*n->shown,wd=b==0?34:18;
		cairo_move_to(cr,x-wd,y);
		cairo_curve_to(cr,x-wd*.45,y,x-wd*.4,y-hgt,x,y-hgt);
		cairo_curve_to(cr,x+wd*.4,y-hgt,x+wd*.45,y,x+wd,y);
		rgba(cr,WZ,n->connected?.22:.07);cairo_fill_preserve(cr);
		if(n->connected) {rgba(cr,WB,.95);cairo_set_line_width(cr,1.3);}
		else {rgba(cr,WC,.55);cairo_set_line_width(cr,1);}
		cairo_stroke(cr);
	}
	cairo_pop_group_to_source(cr);
	cairo_paint_with_alpha(cr,ruler_level);
	cairo_restore(cr);
}

// From Mothership's hull to the relay beacon's rim.
struct link { double ax,ay,ux,uy,len; };
static struct link link_of(const struct net *n,const struct map_devices_scene *s,double k) {
	double x,y;net_pos(n,s,&x,&y);
	double dx=x-s->mx,dy=y-s->my,len=MAX(1e-3,hypot(dx,dy)),ux=dx/len,uy=dy/len;
	double gap=MOTHER_GAP*s->mothership_scale;
	return (struct link){s->mx+ux*gap,s->my+uy*gap,ux,uy,len-gap-(RELAY_R+8)*k};
}
static void link_line(cairo_t *cr,struct link L,double from,double to,double off) {
	double px=-L.uy*off,py=L.ux*off;
	cairo_move_to(cr,L.ax+L.ux*L.len*from+px,L.ay+L.uy*L.len*from+py);
	cairo_line_to(cr,L.ax+L.ux*L.len*to+px,L.ay+L.uy*L.len*to+py);
}
// Once ACTIVATED the link draws back from the beacon to Mothership while
// the satellite docks, then fades. Nothing links them after that.
static void draw_link(cairo_t *cr,const struct net *n,const struct map_devices_scene *s,double k) {
	if(n->phase!=P_DOCK && n->phase!=P_UNLINK) return;
	struct link L=link_of(n,s,k);
	if(L.len<6) return;
	cairo_save(cr);
	cairo_set_line_cap(cr,CAIRO_LINE_CAP_BUTT);
	if(n->phase==P_DOCK) {
		double f=ease_out(n->pt/DOCK_S),from=1-f;
		for(int i=0;i<2;i++) link_line(cr,L,from,1,i?2:-2);
		rgba(cr,WB,(.9-.55*f)*n->shown);cairo_set_line_width(cr,1.2);cairo_stroke(cr);
		// The head runs toward Mothership with a short tail behind it.
		double hx=L.ax+L.ux*L.len*from,hy=L.ay+L.uy*L.len*from,tail=MIN(12,L.len*.4);
		cairo_pattern_t *g=cairo_pattern_create_linear(hx+L.ux*tail,hy+L.uy*tail,hx,hy);
		shell_stop(g,0,WB,0);
		shell_stop(g,1,WB,.95*n->shown);
		cairo_move_to(cr,hx+L.ux*tail,hy+L.uy*tail);cairo_line_to(cr,hx,hy);
		cairo_set_source(cr,g);cairo_set_line_width(cr,1.6);cairo_set_line_cap(cr,CAIRO_LINE_CAP_ROUND);cairo_stroke(cr);
		cairo_pattern_destroy(g);
	} else {
		double beam=ease_out(1-n->pt/UNLINK_S);
		enum condition c=condition_of();
		if(n->connected && c==NET_PORTAL) {
			const double dash[2]={1.5,4};
			cairo_set_dash(cr,dash,2,0);
			link_line(cr,L,0,beam,0);
			rgba(cr,AMBER,.7*n->shown);cairo_set_line_width(cr,1.1);cairo_stroke(cr);
		} else {
			for(int i=0;i<2;i++) link_line(cr,L,0,beam,i?2:-2);
			rgba(cr,n->connected && c!=NET_FULL?AMBER:WZ,.32*n->shown);cairo_set_line_width(cr,1);cairo_stroke(cr);
		}
	}
	cairo_restore(cr);
}

static void draw_sat(cairo_t *cr,const struct net *n,const struct map_devices_scene *s,gboolean motion,double k,gboolean front) {
	gboolean on=n->phase>=P_FLY && n->phase<=P_DOCK,fail=n->phase==P_FAIL;
	if((!on && !fail) || n->shown<=.01) return;
	double bx,by;net_pos(n,s,&bx,&by);
	struct sat p;
	double alpha;
	if(fail) {
		// It drifts off away from the beacon and fades.
		if(!front) return;
		double q=CLAMP(n->pt/FAIL_S,0,1),len=hypot(n->sdx,n->sdy);
		double ux=len>0?n->sdx/len:0,uy=len>0?n->sdy/len:-1;
		p=(struct sat){bx+n->sdx+ux*FAIL_DRIFT*k*ease_out(q),by+n->sdy+uy*FAIL_DRIFT*k*ease_out(q),0,0,0,0,0,0,TRUE,FALSE};
		alpha=1-q;
	} else {
		p=sat_pos(n,s,k);
		if(p.front!=front) return;
		alpha=(p.front?1:.5)*(1-p.dock);
	}
	if(alpha<=.01) return;
	cairo_save(cr);
	cairo_push_group(cr);
	if(p.fly && motion) {
		// Dotted wake along the course already flown.
		const double dash[2]={1.5,4};
		cairo_set_dash(cr,dash,2,0);
		cairo_move_to(cr,p.x0,p.y0);
		for(int i=1;i<=16;i++) {
			double t=p.q*i/16,u=1-t;
			cairo_line_to(cr,u*u*p.x0+2*u*t*p.cx+t*t*p.x,u*u*p.y0+2*u*t*p.cy+t*t*p.y);
		}
		rgba(cr,WZ,.4);cairo_set_line_width(cr,1);cairo_stroke(cr);
		cairo_set_dash(cr,NULL,0,0);
	}
	cairo_translate(cr,p.x,p.y);
	cairo_rotate(cr,atan2(s->my-p.y,s->mx-p.x)+G_PI/2);
	cairo_scale(cr,k,k);
	rgba(cr,WB,.9);cairo_set_line_width(cr,1.2);
	cairo_move_to(cr,-7,0);cairo_line_to(cr,-2.5,0);cairo_move_to(cr,2.5,0);cairo_line_to(cr,7,0);cairo_stroke(cr);
	cairo_rectangle(cr,-2.2,-2.2,4.4,4.4);
	shell_ink(cr,shell_mix(shell.well,shell.glass,.5),1);cairo_fill_preserve(cr);
	rgba(cr,WB,.9);cairo_stroke(cr);
	double blink=motion?(sin(clock_s*2*G_PI/.5)>.6?1:.3):1;
	cairo_new_sub_path(cr);cairo_arc(cr,0,-4,1.1,0,2*G_PI);
	rgba(cr,WB,n->connected?1:blink);cairo_fill(cr);
	cairo_pop_group_to_source(cr);
	cairo_paint_with_alpha(cr,alpha*n->shown);
	cairo_restore(cr);
}

static void mix(cairo_t *cr,unsigned a,unsigned b,double t,double alpha) {
	t=CLAMP(t,0,1);
	cairo_set_source_rgba(cr,((a>>16&255)*(1-t)+(b>>16&255)*t)/255.,((a>>8&255)*(1-t)+(b>>8&255)*t)/255.,
		((a&255)*(1-t)+(b&255)*t)/255.,alpha);
}
// The relay beacon: a larger diamond with an inset rim and a core light. A
// traffic burst flashes the core and sends one ring; a bigger burst reaches
// further. Losing internet (or a portal) dims the core and turns the rim
// amber over OFFLINE_S, with no rings; recovery reverses it.
static void draw_relay(cairo_t *cr,const struct net *n,double x,double y,double r,gboolean motion,double k) {
	gboolean lv=live(n);
	enum condition c=condition_of();
	double off=ease_out(n->offline);
	for(guint i=0;lv && c==NET_FULL && motion && i<n->waves;i++) {
		double age=n->wave_age[i],wk=n->wave_k[i],e=1-pow(1-age,3);
		double R=r+4*k+(RELAY_REACH*k-r-4*k)*e*(.55+.45*wk);
		double a=wk*MIN(1,age/.08)*pow(1-age,1.4)*.9;
		cairo_new_sub_path(cr);cairo_arc(cr,x,y,R,0,2*G_PI);
		rgba(cr,age<.25?WB:WZ,a);cairo_set_line_width(cr,MAX(.7,(.8+1.8*wk)*(1-age)));cairo_stroke(cr);
	}
	diamond(cr,x,y,r);
	shell_ink(cr,shell.well,.95);cairo_fill_preserve(cr);
	double blink=n->phase==P_GROW && motion?.45+.45*sin(clock_s*2*G_PI/.6):1;
	if(n->flash>.05) rgba(cr,WB,.6+.4*n->flash);
	else mix(cr,WC,AMBER,off,.95*blink);
	cairo_set_line_width(cr,1.4);cairo_stroke(cr);
	diamond(cr,x,y,MAX(.5,r-3.2*k));
	mix(cr,WC,AMBER,off,.3);cairo_set_line_width(cr,.8);cairo_stroke(cr);
	double core=(.45+.55*MAX(n->core,n->level*.5))*(1-.75*off);
	cairo_new_sub_path(cr);cairo_arc(cr,x,y,(2+1.4*n->core)*k,0,2*G_PI);
	rgba(cr,WB,core);cairo_fill(cr);
}

// The lock lead: 9 px wide, its body on the text's middle.
static void lock_glyph(cairo_t *cr,double x,double cy,gboolean lit) {
	unsigned ink=shell.machined?shell.metal_ink:lit?WB:WP;
	if(shell.machined && lit) ink=shell_mix(shell.metal_ink,shell.focus_metal,.5);
	shell_ink(cr,ink,lit?1:.85);
	cairo_set_line_width(cr,1);
	cairo_rectangle(cr,round(x)+.5,round(cy-.5)+.5,7,5);
	cairo_new_sub_path(cr);cairo_arc(cr,round(x)+4,round(cy-.5)+.5,2.3,G_PI,0);
	cairo_stroke(cr);
}
static void draw_tag(cairo_t *cr,struct net *n,double x,double y,double k) {
	gboolean big=relay(n);
	PangoLayout *l=map_tag_name_layout(cr,n->ssid,SSID_MAX);
	struct map_tag_style st;
	map_tag_style_init(&st,tag_height(n));
	double off=ease_out(n->offline);
	st.edge=off>.5?map_tag_amber:map_tag_green;
	st.edge.alpha=off>.5?.5:.45;
	st.lead=n->secured?LOCK_LEAD:0;
	// Unfold with the beacon's fade in; a dim saved beacon is fully open.
	st.reveal=CLAMP(n->shown/SAVED_DIM,0,1);
	struct map_tag_seg segs[3];
	int count=0;
	char aps[16];
	if(n->aps>1) {
		g_snprintf(aps,sizeof aps,"×%d",n->aps);
		map_tag_seg_text(&segs[count++],aps,n->count_w,shell_rgba(shell_mix(shell.ok,SHELL_BLACK,.8),.5),
			shell_rgba(WC,.35),shell_rgba(WP,.85));
	}
	map_tag_seg_bars(&segs[count],n->bars,n->bars_from,n->bars_t);
	if(!big) segs[count].width=SMALL_BARS_WIDTH;
	count++;
	if(big && n->offline>0) map_tag_seg_attention(&segs[count++],n->offline);
	double tx=x+diamond_r(n,k)+MAP_TAG_GAP;
	graphene_rect_t box=map_tag_draw(cr,tx,y,l,segs,count,&st);
	g_object_unref(l);
	if(n->secured && st.reveal>=1) lock_glyph(cr,box.origin.x+MAP_TAG_PAD,y,authing(n));
}

static void draw_net(cairo_t *cr,struct net *n,const struct map_devices_scene *s,gboolean motion,double k) {
	if(n->shown<=.01 || !n->placed) return;
	double px,py;net_pos(n,s,&px,&py);
	double sg=.55+.45*n->strength/100.,shake=n->shake>0?sin(n->shake*40)*4*k*n->shake:0;
	double x=px+shake,y=py,m=ease_out(n->morph);
	cairo_save(cr);
	cairo_push_group(cr);
	if(m<1) {
		// The beacon: a small diamond with a still light; it fades as the
		// relay beacon unfolds.
		double r=plain_r(n)*k*(1+m*.8);
		cairo_push_group(cr);
		diamond(cr,x,y,r);
		shell_ink(cr,shell.well,.9);cairo_fill_preserve(cr);
		if(n->flash>.05) rgba(cr,WB,.6+.4*n->flash);
		else rgba(cr,WC,n->named?.35+.6*sg:.3);
		cairo_set_line_width(cr,1.1);cairo_stroke(cr);
		cairo_new_sub_path(cr);cairo_arc(cr,x,y,(n->named?1.8:1.2)*k,0,2*G_PI);
		rgba(cr,WB,n->named?.95:.45);cairo_fill(cr);
		cairo_pop_group_to_source(cr);
		cairo_paint_with_alpha(cr,1-m);
	}
	if(m>0) {
		cairo_push_group(cr);
		draw_relay(cr,n,x,y,RELAY_R*k*(.6+.4*m),motion,k);
		cairo_pop_group_to_source(cr);
		cairo_paint_with_alpha(cr,MIN(1,m*1.6));
	}
	if(n->named && n->ssid) draw_tag(cr,n,x,y,k);
	cairo_pop_group_to_source(cr);
	cairo_paint_with_alpha(cr,n->shown);
	cairo_restore(cr);
}

// Part 0 is the hull ticks and part 1 the ruler. Network i has its link and
// the far half of the satellite's orbit at 2+3i, its body at 3+3i and the
// near half (or the course out) at 4+3i.
guint map_wifi_parts(const struct map_wifi_scene *ws,struct map_devices_rect *bounds,guint max) {
	const struct map_devices_scene *s=&ws->map;
	guint n=nets?2+3*nets->len:2;
	double k=kscale(s);
	for(guint p=0;p<n && p<max;p++) {
		struct map_devices_rect r={0};
		if(p==0) {
			if(presence>0) r=around(s->mx,s->my,(TICK_R+34*.3)*s->mothership_scale+3);
		} else if(p==MAP_WIFI_RULER_PART) {
			if(ruler_level>.01 && ws->ruler.height>0) r=ws->ruler;
		} else {
			const struct net *d=g_ptr_array_index(nets,(p-2)/3);
			if(!d->placed || d->shown<=.01) {bounds[p]=r;continue;}
			double x,y;net_pos(d,s,&x,&y);
			double orbit=aim_r(d,k)+13*k+10*k;
			gboolean sat=d->phase>=P_FLY && d->phase<=P_DOCK;
			switch((p-2)%3) {
			case 0:
				if(d->phase==P_DOCK || d->phase==P_UNLINK) {
					r=(struct map_devices_rect){MIN(x,s->mx)-6,MIN(y,s->my)-6,fabs(x-s->mx)+12,fabs(y-s->my)+12};
				}
				if(sat && d->phase!=P_FLY) r=join(r,around(x,y,orbit));
				break;
			case 1: {
				// The diamond or relay rings, the tag, and room for a shake.
				double z=MAX(RELAY_REACH*k,plain_r(d)*k*1.8)+3+5*k;
				struct map_devices_rect tag=tag_box(d,x,y,k);
				if(tag.width>0) {tag.width+=MAP_TAG_MARK_WIDTH+4*k+2;tag.x-=4*k+1;}
				r=join(around(x,y,z),tag);
				break;
			}
			default:
				if(d->phase==P_FLY) {
					double dx=x-s->mx,dy=y-s->my,c=.25*hypot(dx,dy)+orbit;
					r=(struct map_devices_rect){MIN(x,s->mx)-c,MIN(y,s->my)-c,fabs(dx)+2*c,fabs(dy)+2*c};
				} else if(sat) r=around(x,y,orbit);
				else if(d->phase==P_FAIL) r=around(x+d->sdx,y+d->sdy,(FAIL_DRIFT+10)*k);
			}
		}
		bounds[p]=r;
	}
	return MIN(n,max);
}

void map_wifi_draw_part(cairo_t *cr,const struct map_wifi_scene *ws,gboolean motion,guint part) {
	const struct map_devices_scene *s=&ws->map;
	double k=kscale(s);
	if(part==0) {draw_ticks(cr,s,motion,k);return;}
	if(part==MAP_WIFI_RULER_PART) {draw_ruler(cr,ws);return;}
	if(!nets || (part-2)/3>=nets->len) return;
	struct net *n=g_ptr_array_index(nets,(part-2)/3);
	if(!n->placed) return;
	switch((part-2)%3) {
	case 0: draw_link(cr,n,s,k);draw_sat(cr,n,s,motion,k,FALSE);break;
	case 1: draw_net(cr,n,s,motion,k);break;
	default: draw_sat(cr,n,s,motion,k,TRUE);
	}
}
