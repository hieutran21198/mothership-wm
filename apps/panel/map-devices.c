//go:build linux && cgo && panel

#include "map-fleet.h"
#include "map-devices.h"
#include "map-tag.h"
#include "systems-bluetooth.h"
#include "systems-board.h"
#include <math.h>
#include <string.h>

// Sizes are logical px at fleet scale 1; timings in seconds.
enum { MAX_NAMED=12, MAX_UNNAMED=8 };
// Sonar: a ping every PING_EVERY s; its ring runs across the whole area.
#define PING_EVERY 2.4
#define PING_SPEED 360.
#define SCAN_OPEN_S .12
#define SCAN_CLOSE_S .14
#define TICK_R (FLEET_MOTHERSHIP_REACH+4.)
enum { MAX_PINGS=8 };
#define PLANET_R 18.
#define POP_S .3
#define BURST_S .28
#define MORPH_S .45
#define BURST_STAGGER .07
#define PULSE_SPEED 420.
#define PROBE_SPEED 700.
#define RING_TILT (-.32)
#define MOTHER_GAP 21.
// A connected planet holds still. Pulses run only on events: out on connect
// once the battery arc has run, back to Mothership when the level changes.
// A damped spring kicks it when a pulse lands or leaves; a small wave
// spreads on landing. Crossing to LOW% or less sends one amber ring.
#define BAT_CONNECT_S .6
#define BAT_CHANGE_S .4
#define BAT_WAIT_S .2
#define WARN_S .9
#define LOW 20
#define SPRING_K 160.
#define SPRING_C 9.
#define KICK_IN 1.7
#define KICK_OUT .7
#define WAVE_S .55

// PH_WAIT: a found device hidden until a sonar ring reaches its spot.
enum phase { PH_WAIT, PH_PROBE, PH_IN, PH_HERE, PH_OUT };

struct dev {
	char *path,*name;
	const char *glyph;
	gboolean named,planet,connected,busy,placed;
	int battery;
	double strength,target; // signal 0..1, eased toward target
	double u,v;             // spot relative to the area
	enum phase phase;
	double t,delay,probe_s;
	double morph;           // 0 bubble .. 1 planet
	double pulse;           // pulse progress (<0 idle)
	int dir;                // 1 out to the device, -1 back to Mothership
	gboolean send_in,send_out; // pulses due
	double flash,tag_w;     // tag_w: the name tag's width
	double spin;            // fixed surface angle
	double sx,sv,wave;      // spring offset of the scale and its speed; wave age (<0 none)
	// The battery arc runs from bat_from to battery: bat_t 0..1 after bat_wait.
	double bat_from,bat_t,bat_s,bat_wait,warn; // warn: amber ring age (<0 none)
	gboolean bat_connect;   // the arc runs from empty on connect
};

static GPtrArray *devs;
static GHashTable *spots; // device path -> double[2], a planet's spot for the session
static double clock_s,presence,next_ping; // presence: 0..1 while scanning, for the hull ticks
static double pings[MAX_PINGS],ping_prev[MAX_PINGS];
static guint ping_count;
static gboolean scanning,primed;

static void dev_free(gpointer p) {
	struct dev *d=p;
	g_free(d->path);g_free(d->name);g_free(d);
}
static double kscale(const struct map_devices_scene *s) {return MAX(.6,s->scale);}
static double signal_of(const struct bt_device *b) {return b->has_rssi?CLAMP((b->rssi+95)/45.,0,1):0;}
static double radius(const struct dev *d,double k) {
	if(d->planet) return PLANET_R*k;
	return (d->named?10+4*d->strength:5.5)*k;
}
static void dev_pos(const struct dev *d,const struct map_devices_scene *s,double *x,double *y) {
	*x=s->area.x+d->u*s->area.width;
	*y=s->area.y+d->v*s->area.height;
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
// Horizontal reach of the tilted battery ring round a planet of radius r.
static double ring_reach(double r,double k) {
	double rx=r+8*k;
	return rx*sqrt(cos(RING_TILT)*cos(RING_TILT)+.09*sin(RING_TILT)*sin(RING_TILT));
}
// The name tag starts MAP_TAG_GAP after the painted reach: the battery ring
// of a planet, the rim of a bubble.
static double tag_offset(const struct dev *d,double k) {
	double bubble=(d->named?10+4*d->strength:5.5)*k,planet=ring_reach(PLANET_R*k,k);
	double m=d->planet?d->morph:0;
	return bubble+(planet-bubble)*m+MAP_TAG_GAP;
}
static double tag_height(const struct dev *d) {return d->planet?MAP_TAG_HEIGHT:MAP_TAG_SMALL_HEIGHT;}
static struct map_devices_rect tag_box(const struct dev *d,double x,double y,double k) {
	if(!d->named || d->tag_w<=0) return (struct map_devices_rect){0};
	double h=tag_height(d);
	return (struct map_devices_rect){x+tag_offset(d,k)-1,y-h/2-1,d->tag_w+2,h+2};
}
static char *tag_text(const struct dev *d) {
	return d->busy && !d->planet?g_strdup_printf("%s · pairing",d->name):g_strdup(d->name);
}
static void measure_tag(struct dev *d) {
	if(!d->named || !d->name) {d->tag_w=0;return;}
	g_autofree char *text=tag_text(d);
	PangoLayout *l=map_tag_name_layout(NULL,text,0);
	struct map_tag_seg seg={.width=d->planet && d->battery>=0?MAP_TAG_BATTERY_WIDTH:0};
	d->tag_w=map_tag_width(l,0,&seg,1);
	g_object_unref(l);
}
static struct map_devices_rect dev_box(const struct dev *d,double x,double y,double k) {
	double r=radius(d,k),w=d->planet?ring_reach(r,k):r;
	return join((struct map_devices_rect){x-w,y-r-4*k,2*w,2*(r+4*k)},tag_box(d,x,y,k));
}
// The battery level the arc and compartment show now, or -1 without one.
static double bat_level(const struct dev *d) {
	if(d->battery<0) return -1;
	if(d->bat_t>=1) return d->battery;
	return d->bat_from+(d->battery-d->bat_from)*(1-pow(1-CLAMP(d->bat_t,0,1),3));
}
// Amber at LOW% or less. The connect run fills from empty in its final colour.
static gboolean bat_low(const struct dev *d) {
	double l=bat_level(d);
	if(l<0) return FALSE;
	return (d->bat_connect && d->bat_t<1?d->battery:l)<=LOW;
}
// Connecting: the arc runs from empty after wait, then the landing pulse.
static void connect_run(struct dev *d,double wait) {
	d->bat_connect=TRUE;d->bat_from=0;d->bat_t=0;d->bat_s=BAT_CONNECT_S;d->bat_wait=wait;
	d->send_in=TRUE;d->send_out=FALSE;d->warn=-1;
}
static double gap(struct map_devices_rect a,struct map_devices_rect b) {
	return MAX(MAX(b.x-(a.x+a.width),a.x-(b.x+b.width)),MAX(b.y-(a.y+a.height),a.y-(b.y+b.height)));
}
static struct dev *find(const char *path) {
	for(guint i=0;devs && i<devs->len;i++) {
		struct dev *d=g_ptr_array_index(devs,i);
		if(d->phase!=PH_OUT && g_str_equal(d->path,path)) return d;
	}
	return NULL;
}
static void leave(struct dev *d,gboolean motion,double delay) {
	if(!motion || d->phase==PH_WAIT) {g_ptr_array_remove(devs,d);return;}
	d->phase=PH_OUT;d->t=0;d->delay=delay;d->pulse=-1;
	d->send_in=d->send_out=FALSE;
}
static void update(struct dev *d,const struct bt_device *b,gboolean motion) {
	gboolean animate=motion && primed && d->planet && d->phase!=PH_OUT;
	if(g_strcmp0(d->name,b->name)) {g_free(d->name);d->name=g_strdup(b->name);}
	d->named=b->named || b->paired;
	d->glyph=d->named?systems_bt_glyph(b->icon):NULL;
	d->busy=b->busy;
	double shown=bat_level(d);
	int was=d->battery;
	d->battery=b->battery;
	if(d->connected!=b->connected) {
		// Disconnecting ends the pulses at once.
		d->pulse=-1;d->dir=1;d->send_in=d->send_out=FALSE;
		if(!b->connected) {
			d->flash=0;
			if(d->planet && d->phase==PH_PROBE) {d->phase=PH_IN;d->t=0;}
		}
		d->connected=b->connected;
		if(d->connected && animate) connect_run(d,d->phase==PH_IN?BAT_WAIT_S:0);
		else d->bat_t=1;
	} else if(was!=d->battery) {
		gboolean running=d->bat_connect && (d->bat_wait>0 || d->bat_t<1);
		if(!animate || !d->connected || d->battery<0) d->bat_t=1;
		else if(!running) {
			// A first level fills from empty; a change runs on and pulses back.
			d->bat_connect=FALSE;d->bat_from=was<0?0:MAX(0,shown);d->bat_t=0;d->bat_wait=0;
			d->bat_s=was<0?BAT_CONNECT_S:BAT_CHANGE_S;
			if(was>=0) d->send_out=TRUE;
		}
	}
	d->target=signal_of(b);
	measure_tag(d);
}
static void enter(const struct bt_device *b,gboolean planet,gboolean motion) {
	struct dev *d=g_new0(struct dev,1);
	d->path=g_strdup(b->path);
	d->battery=-1;d->bat_t=1;d->warn=-1;d->wave=-1;
	update(d,b,motion);
	d->strength=d->target;
	d->planet=planet;
	d->morph=planet?1:0;
	d->pulse=-1;d->dir=1;
	d->spin=(g_str_hash(b->path)%628)/100.;
	measure_tag(d);
	// A connected planet fades in, runs its battery arc and gets the landing
	// pulse. A scan can show a disconnected planet; it only fades in.
	if(!primed || !motion) d->phase=PH_HERE;
	else if(!planet) d->phase=PH_WAIT;
	else {
		d->phase=PH_IN;
		if(d->connected) connect_run(d,BAT_WAIT_S);
	}
	g_ptr_array_add(devs,d);
}
// A device paired from its bubble becomes a planet where it stands.
static void become_planet(struct dev *d,gboolean motion) {
	d->planet=TRUE;
	d->morph=motion?0:1;
	d->flash=motion?1:0;
	d->pulse=-1;d->dir=1;
	if(!d->connected && (d->phase==PH_WAIT || d->phase==PH_PROBE)) {
		d->phase=PH_IN;d->t=0;
	}
	if(motion && primed && d->connected) connect_run(d,MORPH_S);
	else {d->bat_t=1;d->send_in=d->send_out=FALSE;}
	measure_tag(d);
	if(d->placed) {
		double *spot=g_new(double,2);spot[0]=d->u;spot[1]=d->v;
		g_hash_table_replace(spots,g_strdup(d->path),spot);
	}
}

void map_devices_sync(gboolean motion) {
	if(!devs) {
		devs=g_ptr_array_new_with_free_func(dev_free);
		spots=g_hash_table_new_full(g_str_hash,g_str_equal,g_free,g_free);
	}
	enum bt_state state=bt_state(NULL);
	gboolean on=state==BT_ON;
	gboolean was=scanning;
	scanning=on && bt_scanning();
	if(scanning && !was) next_ping=clock_s;
	// path -> bt_device, with planet wanted when the value is tagged.
	GHashTable *want=g_hash_table_new(g_str_hash,g_str_equal);
	GHashTable *as_planet=g_hash_table_new(g_str_hash,g_str_equal);
	if(on) {
		GPtrArray *paired=bt_paired();
		for(guint i=0;i<paired->len;i++) {
			struct bt_device *b=g_ptr_array_index(paired,i);
			if(!b->connected && !scanning) continue;
			g_hash_table_insert(want,b->path,b);
			g_hash_table_add(as_planet,b->path);
		}
		GPtrArray *near=bt_nearby(NULL),*unnamed=bt_unnamed();
		for(guint i=0;i<near->len && i<MAX_NAMED;i++) {
			struct bt_device *b=g_ptr_array_index(near,i);
			if(!g_hash_table_contains(as_planet,b->path) && (scanning || (b->busy && find(b->path)))) g_hash_table_insert(want,b->path,b);
		}
		for(guint i=0;scanning && i<unnamed->len && i<MAX_UNNAMED;i++) {
			struct bt_device *b=g_ptr_array_index(unnamed,i);
			g_hash_table_insert(want,b->path,b);
		}
	}
	// Leaving: bursts follow one another; planets shrink at once.
	double stagger=0;
	for(guint i=devs->len;i-->0;) {
		struct dev *d=g_ptr_array_index(devs,i);
		if(d->phase==PH_OUT || g_hash_table_contains(want,d->path)) continue;
		gboolean planet=d->planet;
		leave(d,motion,planet?0:stagger);
		if(!planet) stagger+=BURST_STAGGER;
	}
	GHashTableIter it;gpointer key,value;
	g_hash_table_iter_init(&it,want);
	while(g_hash_table_iter_next(&it,&key,&value)) {
		const struct bt_device *b=value;
		gboolean planet=g_hash_table_contains(as_planet,key);
		struct dev *d=find(key);
		if(d && d->planet && !planet) {
			leave(d,motion,0);
			d=NULL;
		}
		if(!d) {enter(b,planet,motion);continue;}
		update(d,b,motion);
		if(planet && !d->planet) become_planet(d,motion);
	}
	g_hash_table_unref(as_planet);
	g_hash_table_unref(want);
	if(state!=BT_LOADING) primed=TRUE;
	if(!motion) map_devices_settle();
}

static double reach(const struct map_devices_scene *s) {
	double m=0;
	for(int i=0;i<4;i++) {
		double x=s->area.x+(i&1?s->area.width:0),y=s->area.y+(i&2?s->area.height:0);
		m=MAX(m,hypot(x-s->mx,y-s->my));
	}
	return m;
}
static void start_probe(struct dev *d,const struct map_devices_scene *s,double k) {
	double x,y;dev_pos(d,s,&x,&y);
	d->phase=PH_PROBE;d->t=0;
	d->probe_s=CLAMP(hypot(x-s->mx,y-s->my)/(PROBE_SPEED*k),.3,1.2);
}

// Best of random candidates, clear of the scene, the other devices and
// Mothership. A planet returns to its remembered spot while that is free.
static double room_at(const struct dev *d,const struct map_devices_scene *s,double u,double v,double k) {
	double x=s->area.x+u*s->area.width,y=s->area.y+v*s->area.height;
	struct map_devices_rect me=dev_box(d,x,y,k);
	double room=120,r=30*k;
	room=MIN(room,gap(me,(struct map_devices_rect){s->mx-r,s->my-r,2*r,2*r}));
	for(guint i=0;i<s->avoid_count;i++) room=MIN(room,gap(me,s->avoid[i]));
	for(guint i=0;i<devs->len;i++) {
		const struct dev *o=g_ptr_array_index(devs,i);
		if(o==d || !o->placed || o->phase==PH_OUT) continue;
		double ox,oy;dev_pos(o,s,&ox,&oy);
		room=MIN(room,gap(me,dev_box(o,ox,oy,k)));
	}
	return room;
}
static void place_one(struct dev *d,const struct map_devices_scene *s) {
	double k=kscale(s);
	const double *saved=d->planet?g_hash_table_lookup(spots,d->path):NULL;
	if(saved && room_at(d,s,saved[0],saved[1],k)>=6) {d->u=saved[0];d->v=saved[1];}
	else {
		struct map_devices_rect box=dev_box(d,0,0,k);
		double w=MAX(1,s->area.width),h=MAX(1,s->area.height);
		double u0=CLAMP(-box.x/w,0,.5),u1=CLAMP(1-(box.x+box.width)/w,.5,1);
		double v0=CLAMP(-box.y/h,0,.5),v1=CLAMP(1-(box.y+box.height)/h,.5,1);
		double best=-1e9;
		for(int c=0;c<60;c++) {
			double u=g_random_double_range(u0,u1),v=g_random_double_range(v0,v1);
			double room=room_at(d,s,u,v,k);
			if(room>best) {best=room;d->u=u;d->v=v;}
			if(room>=60) break;
		}
	}
	d->placed=TRUE;
	if(d->planet) {
		double *spot=g_new(double,2);spot[0]=d->u;spot[1]=d->v;
		g_hash_table_replace(spots,g_strdup(d->path),spot);
	}
	if(d->phase==PH_PROBE) start_probe(d,s,k);
}
void map_devices_place(const struct map_devices_scene *scene) {
	for(guint i=0;devs && i<devs->len;i++) {
		struct dev *d=g_ptr_array_index(devs,i);
		if(!d->placed) place_one(d,scene);
	}
}

// The link from Mothership's hull to the device's rim.
struct link { double ax,ay,bx,by,len; };
static struct link link_of(const struct dev *d,const struct map_devices_scene *s,double k) {
	double x,y;dev_pos(d,s,&x,&y);
	double dx=x-s->mx,dy=y-s->my,len=MAX(1e-3,hypot(dx,dy)),ux=dx/len,uy=dy/len,r=radius(d,k);
	double gap=MOTHER_GAP*s->mothership_scale;
	return (struct link){s->mx+ux*gap,s->my+uy*gap,x-ux*(r+5*k),y-uy*(r+5*k),len-gap-r-5*k};
}

void map_devices_step(double dt,const struct map_devices_scene *s) {
	if(!devs) return;
	double k=kscale(s);
	clock_s+=dt;
	presence=scanning?MIN(1,presence+dt/SCAN_OPEN_S):MAX(0,presence-dt/SCAN_CLOSE_S);
	// Rings already out keep travelling after the scan ends, then fade.
	double far=reach(s);
	guint kept=0;
	for(guint i=0;i<ping_count;i++) {
		ping_prev[i]=pings[i];
		pings[i]+=PING_SPEED*k*dt;
		if(pings[i]<far) {ping_prev[kept]=ping_prev[i];pings[kept++]=pings[i];}
	}
	ping_count=kept;
	if(scanning && clock_s>=next_ping && ping_count<MAX_PINGS) {
		ping_prev[ping_count]=0;pings[ping_count++]=0;
		next_ping=clock_s+PING_EVERY;
	}
	for(guint i=devs->len;i-->0;) {
		struct dev *d=g_ptr_array_index(devs,i);
		d->strength+=(d->target-d->strength)*MIN(1,dt*2);
		d->flash*=exp(-dt*5);
		if(d->planet && d->morph<1) d->morph=MIN(1,d->morph+dt/MORPH_S);
		if(d->planet) {
			if(d->bat_wait>0) d->bat_wait=MAX(0,d->bat_wait-dt);
			else if(d->bat_t<1) {
				double was=bat_level(d);
				d->bat_t=MIN(1,d->bat_t+dt/MAX(.05,d->bat_s));
				double now=bat_level(d);
				if(!d->bat_connect && was>LOW && now>=0 && now<=LOW) d->warn=0;
			}
			if(d->warn>=0 && (d->warn+=dt/WARN_S)>=1) d->warn=-1;
			// Semi-implicit Euler in short steps keeps the stiff spring stable.
			int n=(int)ceil(dt*240);
			for(int j=0;j<n;j++) {
				double h=dt/n;
				d->sv+=(-SPRING_K*d->sx-SPRING_C*d->sv)*h;d->sx+=d->sv*h;
			}
			if(fabs(d->sx)<1e-4 && fabs(d->sv)<1e-3) d->sx=d->sv=0;
			if(d->wave>=0 && (d->wave+=dt/WAVE_S)>=1) d->wave=-1;
		}
		switch(d->phase) {
		case PH_WAIT: {
			double x,y;dev_pos(d,s,&x,&y);
			double dist=hypot(x-s->mx,y-s->my);
			gboolean hit=FALSE;
			for(guint p=0;p<ping_count;p++) hit|=ping_prev[p]<dist && pings[p]>=dist;
			if(hit) {d->phase=PH_IN;d->t=0;d->flash=1;}
			// No ring will come: a pairing bubble or a new planet probes in.
			else if(d->busy || d->planet || (!scanning && !ping_count)) start_probe(d,s,k);
			break;
		}
		case PH_PROBE:
			d->t+=dt/MAX(.05,d->probe_s);
			if(d->t>=1) {d->phase=PH_IN;d->t=0;}
			break;
		case PH_IN:
			d->t+=dt/POP_S;
			if(d->t>=1) {d->phase=PH_HERE;d->t=0;}
			break;
		case PH_OUT:
			d->t+=dt;
			if(d->t>=d->delay+BURST_S) g_ptr_array_remove_index(devs,i);
			break;
		case PH_HERE:
			if(!d->planet || !d->connected) break;
			if(d->pulse<0) {
				if(d->send_in && d->bat_wait<=0 && d->bat_t>=1 && d->morph>=1) {d->send_in=FALSE;d->pulse=0;d->dir=1;}
				else if(d->send_out) {
					d->send_out=FALSE;d->pulse=0;d->dir=-1;
					d->sv-=KICK_OUT; // sending one back: a small squeeze
				}
			}
			if(d->pulse>=0) {
				struct link l=link_of(d,s,k);
				d->pulse+=dt/MAX(.45,l.len/(PULSE_SPEED*k));
				if(d->pulse>=1) {
					if(d->dir>0) {d->flash=1;d->sv+=KICK_IN;d->wave=0;}
					d->pulse=-1;
				}
			}
			break;
		}
	}
}

void map_devices_settle(void) {
	presence=scanning?1:0;
	ping_count=0;
	for(guint i=devs?devs->len:0;i-->0;) {
		struct dev *d=g_ptr_array_index(devs,i);
		if(d->phase==PH_OUT) {g_ptr_array_remove_index(devs,i);continue;}
		d->phase=PH_HERE;d->t=0;
		d->morph=d->planet?1:0;
		d->pulse=-1;d->flash=0;
		d->strength=d->target;
		d->send_in=d->send_out=FALSE;
		d->bat_t=1;d->bat_wait=0;d->warn=-1;
		d->sx=d->sv=0;d->wave=-1;
	}
}

gboolean map_devices_visible(void) {return scanning || presence>0 || ping_count || (devs && devs->len);}
gboolean map_devices_animating(void) {
	if(scanning || presence>0 || ping_count) return TRUE;
	for(guint i=0;devs && i<devs->len;i++) {
		const struct dev *d=g_ptr_array_index(devs,i);
		if(d->phase!=PH_HERE || d->morph<1 || d->flash>.02 || d->sx!=0 || d->wave>=0) return TRUE;
		if(d->planet && (d->pulse>=0 || d->send_in || d->send_out || d->bat_wait>0 || d->bat_t<1 || d->warn>=0)) return TRUE;
	}
	return FALSE;
}

guint map_devices_avoid(const struct map_devices_scene *s,struct map_devices_rect *out,guint max) {
	guint n=0;
	double k=kscale(s);
	for(guint i=0;devs && i<devs->len && n<max;i++) {
		const struct dev *d=g_ptr_array_index(devs,i);
		if(!d->placed || d->phase==PH_OUT) continue;
		double x,y;dev_pos(d,s,&x,&y);
		out[n++]=dev_box(d,x,y,k);
	}
	return n;
}

static gboolean planet_target(const struct dev *d) {
	return d->planet && d->placed && d->phase==PH_HERE;
}

gboolean map_devices_planet(const struct map_devices_scene *s,const char *path,
		struct map_devices_rect *footprint,struct map_devices_rect *focus) {
	struct dev *d=path?find(path):NULL;
	if(!d || !planet_target(d)) return FALSE;
	double x,y,k=kscale(s);
	dev_pos(d,s,&x,&y);
	*footprint=dev_box(d,x,y,k);
	// Clear the battery orbit and stop the corner marks above the label.
	double rx=radius(d,k)+10*k,ry=radius(d,k)+4*k;
	*focus=(struct map_devices_rect){x-rx,y-ry,rx*2,ry*2};
	return TRUE;
}

const char *map_devices_next_planet(const char *after,gboolean reverse) {
	gboolean take_next=after==NULL;
	for(guint i=0;devs && i<devs->len;i++) {
		const struct dev *d=g_ptr_array_index(devs,reverse?devs->len-i-1:i);
		if(!planet_target(d)) continue;
		if(take_next) return d->path;
		if(g_str_equal(d->path,after)) take_next=TRUE;
	}
	return NULL;
}

enum map_device_hit map_devices_hit(const struct map_devices_scene *s,double px,double py,const char **path) {
	double k=kscale(s);
	for(guint i=devs?devs->len:0;i-->0;) {
		const struct dev *d=g_ptr_array_index(devs,i);
		if(!d->placed || (d->phase!=PH_HERE && d->phase!=PH_IN)) continue;
		double x,y,r=radius(d,k);
		dev_pos(d,s,&x,&y);
		struct map_devices_rect tag=tag_box(d,x,y,k);
		gboolean on_tag=tag.width>0 && px>=tag.x && px<=tag.x+tag.width && py>=tag.y && py<=tag.y+tag.height;
		if(hypot(px-x,py-y)>r*(d->planet?MAX(1,1+d->sx):1)+1 && !on_tag) continue;
		if(!planet_target(d)) return MAP_DEVICE_NEARBY;
		*path=d->path;
		return MAP_DEVICE_PLANET;
	}
	return MAP_DEVICE_MISS;
}

/* ---- paint ---- */
static void rgba(cairo_t *cr,unsigned rgb,double a) {
	cairo_set_source_rgba(cr,(rgb>>16&255)/255.,(rgb>>8&255)/255.,(rgb&255)/255.,a);
}
// Bluetooth purple: main, bright and dim. The battery warning stays amber.
#define PURPLE 0xb38fff
#define BRIGHT 0xdcccff
#define DIM 0x9a7be6
#define AMBER 0xf7b057
static double ease_out(double t) {t=CLAMP(t,0,1);return 1-pow(1-t,3);}
static double ease_in_out(double t) {t=CLAMP(t,0,1);return t<.5?4*t*t*t:1-pow(-2*t+2,3)/2;}
static double ease_back(double t) {t=CLAMP(t,0,1);double c=1.7;return 1+(c+1)*pow(t-1,3)+c*pow(t-1,2);}

// Transponder ticks: four still short arcs round the hull, and a flash ring
// as each ping leaves.
static void draw_ticks(cairo_t *cr,const struct map_devices_scene *s,gboolean motion,double k) {
	if(presence<=0) return;
	double x=s->mx,y=s->my,a0=0,scale=s->mothership_scale,R=TICK_R*scale;
	cairo_save(cr);
	cairo_push_group(cr);
	for(int i=0;i<4;i++) {
		double a=a0+i*G_PI/2;
		cairo_new_sub_path(cr);cairo_arc(cr,x,y,R,a-.22,a+.22);
	}
	rgba(cr,BRIGHT,.85);cairo_set_line_width(cr,1.3*scale);cairo_set_line_cap(cr,CAIRO_LINE_CAP_ROUND);cairo_stroke(cr);
	for(guint i=0;motion && i<ping_count;i++) {
		if(pings[i]>=34*k) continue;
		cairo_new_sub_path(cr);cairo_arc(cr,x,y,R+(pings[i]/k)*.3*scale,0,2*G_PI);
		rgba(cr,BRIGHT,.8*(1-pings[i]/(34*k)));cairo_set_line_width(cr,1.4*scale);cairo_stroke(cr);
	}
	cairo_pop_group_to_source(cr);
	cairo_paint_with_alpha(cr,CLAMP(presence*1.4,0,1));
	cairo_restore(cr);
}

guint map_devices_rings(const struct map_devices_scene *s,gboolean motion,struct map_devices_ring *out,guint max) {
	double far=reach(s);
	if(far<=0) return 0;
	guint n=0;
	if(!motion) {
		// Motion Off: three still rings while the scan runs.
		static const double at[3]={.22,.5,.78};
		for(int i=0;scanning && i<3 && n<max;i++,n++) out[n]=(struct map_devices_ring){far*at[i],.55*pow(1-at[i],1.3)};
		return n;
	}
	for(guint i=0;i<ping_count && n<max;i++) {
		double a=.55*pow(1-pings[i]/far,1.3);
		if(a>.01) out[n++]=(struct map_devices_ring){pings[i],a};
	}
	return n;
}

static void draw_head(cairo_t *cr,struct link l,double p,int dir,double k) {
	if(l.len<=4) return;
	double hx=l.ax+(l.bx-l.ax)*p,hy=l.ay+(l.by-l.ay)*p;
	double ux=(l.bx-l.ax)/l.len*dir,uy=(l.by-l.ay)/l.len*dir,tail=MIN(14*k,l.len*.5);
	cairo_pattern_t *g=cairo_pattern_create_linear(hx-ux*tail,hy-uy*tail,hx,hy);
	cairo_pattern_add_color_stop_rgba(g,0,.86,.80,1,0);
	cairo_pattern_add_color_stop_rgba(g,1,.86,.80,1,.95);
	cairo_move_to(cr,hx-ux*tail,hy-uy*tail);cairo_line_to(cr,hx,hy);
	cairo_set_source(cr,g);cairo_set_line_width(cr,1.6);cairo_set_line_cap(cr,CAIRO_LINE_CAP_ROUND);cairo_stroke(cr);
	cairo_pattern_destroy(g);
	cairo_new_sub_path(cr);cairo_arc(cr,hx,hy,1.8,0,2*G_PI);rgba(cr,BRIGHT,1);cairo_fill(cr);
}
static void glyph_at(cairo_t *cr,const char *glyph,double x,double y,double g,double a) {
	if(!glyph) return;
	cairo_save(cr);
	cairo_translate(cr,x-10*g,y-10*g);cairo_scale(cr,g,g);
	cairo_new_path(cr);
	systems_glyph_path(cr,glyph);
	cairo_restore(cr);
	cairo_set_source_rgba(cr,.93,.90,1,a);cairo_set_line_width(cr,1.3);
	cairo_set_line_cap(cr,CAIRO_LINE_CAP_ROUND);cairo_set_line_join(cr,CAIRO_LINE_JOIN_ROUND);cairo_stroke(cr);
}

// Glass bubble: faint body, rim by signal, glint and class glyph.
static void bubble_body(cairo_t *cr,const struct dev *d,double x,double y,double r,double s,gboolean motion,double k) {
	gboolean link=d->planet;
	cairo_pattern_t *g=cairo_pattern_create_radial(x-r*.35,y-r*.4,r*.1,x,y,r);
	cairo_pattern_add_color_stop_rgba(g,0,.60,.48,.90,link?.2:.12*s);
	cairo_pattern_add_color_stop_rgba(g,1,.03,.086,.118,link?.88:.55*s);
	cairo_new_sub_path(cr);cairo_arc(cr,x,y,r,0,2*G_PI);
	cairo_set_source(cr,g);cairo_fill_preserve(cr);
	cairo_pattern_destroy(g);
	if(d->busy) {
		const double dash[2]={3*k,3*k};
		cairo_set_dash(cr,dash,2,motion?-clock_s*14*k:0);
	}
	if(d->flash>.02) rgba(cr,BRIGHT,.6+.4*d->flash);
	else rgba(cr,PURPLE,link?.95:.4+.5*s);
	cairo_set_line_width(cr,link?1.2:1);cairo_stroke(cr);
	cairo_set_dash(cr,NULL,0,0);
	cairo_new_sub_path(cr);cairo_arc(cr,x,y,MAX(.5,r-1.6),-2.5,-1.75);
	cairo_set_source_rgba(cr,.93,.90,1,.5*s);cairo_set_line_width(cr,1);cairo_set_line_cap(cr,CAIRO_LINE_CAP_ROUND);cairo_stroke(cr);
	glyph_at(cr,d->glyph,x,y,r/22,link?.95:.55+.4*s);
}

// Tilted orbit ring; its lit length is the battery level. Two halves so
// the front one crosses over the planet.
static void ring_half(cairo_t *cr,const struct dev *d,double x,double y,double r,double k,double tilt,gboolean front) {
	double rx=r+8*k,ry=rx*.3,h0=front?0:G_PI,h1=front?G_PI:2*G_PI;
	double bat=bat_level(d);
	cairo_save(cr);
	cairo_translate(cr,x,y);cairo_rotate(cr,tilt);cairo_scale(cr,rx,ry);
	cairo_new_path(cr);cairo_arc(cr,0,0,1,h0,h1);
	cairo_restore(cr);
	if(bat>=0) cairo_set_source_rgba(cr,96/255.,128/255.,142/255.,.75);
	else rgba(cr,PURPLE,.5);
	cairo_set_line_width(cr,1.4);cairo_set_line_cap(cr,CAIRO_LINE_CAP_BUTT);cairo_stroke(cr);
	if(bat<0) return;
	// Lit from the left end, over the back, then along the front.
	double end=G_PI+2*G_PI*CLAMP(bat,0,100)/100.,a=front?0:G_PI,b=front?end-2*G_PI:MIN(end,2*G_PI);
	if(b<=a) return;
	cairo_save(cr);
	cairo_translate(cr,x,y);cairo_rotate(cr,tilt);cairo_scale(cr,rx,ry);
	cairo_new_path(cr);cairo_arc(cr,0,0,1,a,b);
	cairo_restore(cr);
	rgba(cr,bat_low(d)?AMBER:DIM,.95);cairo_stroke(cr);
}
static void planet_body(cairo_t *cr,const struct dev *d,double x,double y,double r,double k) {
	double tilt=RING_TILT+1.4*d->sx;
	ring_half(cr,d,x,y,r,k,tilt,FALSE);
	cairo_pattern_t *g=cairo_pattern_create_radial(x-r*.45,y-r*.45,r*.15,x,y,r*1.05);
	cairo_pattern_add_color_stop_rgb(g,0,0x1f/255.,0x45/255.,0x53/255.);
	cairo_pattern_add_color_stop_rgb(g,.7,0x0f/255.,0x26/255.,0x31/255.);
	cairo_pattern_add_color_stop_rgb(g,1,0x08/255.,0x14/255.,0x1b/255.);
	cairo_new_sub_path(cr);cairo_arc(cr,x,y,r,0,2*G_PI);
	cairo_set_source(cr,g);cairo_fill(cr);
	cairo_pattern_destroy(g);
	cairo_save(cr);
	cairo_new_sub_path(cr);cairo_arc(cr,x,y,r,0,2*G_PI);cairo_clip(cr);
	// Surface bands follow the ring tilt. Spots sit still on the surface,
	// flattening toward the limbs.
	cairo_save(cr);
	cairo_translate(cr,x,y);cairo_rotate(cr,tilt);
	static const double spots_at[4][3]={{.38,.3,.22},{-.3,2.4,.18},{.02,4.2,.26},{-.55,5.4,.15}};
	for(int i=0;i<4;i++) {
		double a=spots_at[i][1]+d->spin,c=cos(a),lat=spots_at[i][0],sz=spots_at[i][2];
		if(c<=.04) continue;
		cairo_save(cr);
		cairo_translate(cr,sin(a)*sqrt(1-lat*lat)*r,lat*r);cairo_scale(cr,sz*r*c,sz*r*.62);
		cairo_new_path(cr);cairo_arc(cr,0,0,1,0,2*G_PI);
		cairo_restore(cr);
		rgba(cr,DIM,.24*c);cairo_fill_preserve(cr);
		rgba(cr,PURPLE,.6*c);cairo_set_line_width(cr,.8);cairo_stroke(cr);
	}
	static const double bands[3][2]={{-.55,.8},{-.15,1},{.3,.85}};
	for(int i=0;i<3;i++) {
		cairo_save(cr);
		cairo_translate(cr,0,bands[i][0]*r);cairo_scale(cr,bands[i][1]*r,.1*r);
		cairo_new_path(cr);cairo_arc(cr,0,0,1,0,G_PI);
		cairo_restore(cr);
		rgba(cr,PURPLE,.3);cairo_set_line_width(cr,1);cairo_stroke(cr);
	}
	cairo_restore(cr);
	// Night side to the lower right.
	cairo_new_path(cr);
	cairo_arc(cr,x+r*.35,y+r*.35,r*1.05,0,2*G_PI);
	cairo_new_sub_path(cr);
	cairo_arc_negative(cr,x-r*.2,y-r*.2,r*1.05,2*G_PI,0);
	cairo_set_fill_rule(cr,CAIRO_FILL_RULE_EVEN_ODD);
	cairo_set_source_rgba(cr,3/255.,9/255.,13/255.,.62);cairo_fill(cr);
	cairo_set_fill_rule(cr,CAIRO_FILL_RULE_WINDING);
	cairo_restore(cr);
	cairo_new_sub_path(cr);cairo_arc(cr,x,y,r,0,2*G_PI);
	if(d->flash>.02) rgba(cr,BRIGHT,.6+.4*d->flash);
	else rgba(cr,PURPLE,.9);
	cairo_set_line_width(cr,1.1);cairo_stroke(cr);
	glyph_at(cr,d->glyph,x,y,r/24,.95);
	ring_half(cr,d,x,y,r,k,tilt,TRUE);
	if(d->wave>=0) {
		cairo_new_sub_path(cr);cairo_arc(cr,x,y,r+3*k+16*k*ease_out(d->wave),0,2*G_PI);
		rgba(cr,BRIGHT,.55*(1-d->wave));cairo_set_line_width(cr,1.2*(1-d->wave)+.3);cairo_stroke(cr);
	}
	if(d->warn>=0) {
		double R=PLANET_R*k;
		cairo_new_sub_path(cr);cairo_arc(cr,x,y,R+4*k+26*k*ease_out(d->warn),0,2*G_PI);
		rgba(cr,AMBER,.7*(1-d->warn));cairo_set_line_width(cr,1.3);cairo_stroke(cr);
	}
}

// The purple glass tag to the right: the name and, for a planet with a
// reported level, a battery compartment (amber at LOW% or less).
static void draw_tag(cairo_t *cr,struct dev *d,double x,double y,double k,double reveal,double alpha) {
	if(alpha<=0 || reveal<=0) return;
	g_autofree char *text=tag_text(d);
	PangoLayout *l=map_tag_name_layout(cr,text,0);
	struct map_tag_style st;
	map_tag_style_init(&st,tag_height(d));
	st.edge=map_tag_purple;
	if(!d->planet) st.edge.alpha=.45;
	st.reveal=reveal;
	struct map_tag_seg seg;
	char pct[8];
	double level=d->planet?bat_level(d):-1;
	int n=0;
	if(level>=0) {
		gboolean low=bat_low(d);
		g_snprintf(pct,sizeof pct,"%d%%",(int)round(level));
		map_tag_seg_text(&seg,pct,MAP_TAG_BATTERY_WIDTH,
			low?(GdkRGBA){80/255.,48/255.,10/255.,.92}:(GdkRGBA){44/255.,32/255.,92/255.,.9},
			low?(GdkRGBA){.97,.69,.34,.8}:(GdkRGBA){.66,.55,1,.7},
			low?(GdkRGBA){.97,.69,.34,1}:(GdkRGBA){.94,.92,1,1});
		n=1;
	}
	d->tag_w=map_tag_width(l,0,&seg,n);
	if(alpha<1) cairo_push_group(cr);
	map_tag_draw(cr,x+tag_offset(d,k),y,l,&seg,n,&st);
	if(alpha<1) {cairo_pop_group_to_source(cr);cairo_paint_with_alpha(cr,alpha);}
	g_object_unref(l);
}

static void draw_dev(cairo_t *cr,struct dev *d,const struct map_devices_scene *s,gboolean motion,double k) {
	if(d->phase==PH_PROBE || d->phase==PH_WAIT) return;
	double scale=1,alpha=1,out=0,reveal=1,m=d->planet?d->morph:0;
	// A planet fades in; a bubble pops. The tag unfolds and folds back.
	if(d->phase==PH_IN) {
		if(d->planet) alpha=ease_out(d->t);
		else {scale=ease_back(d->t);alpha=CLAMP(d->t*3,0,1);}
		reveal=d->t;
	}
	if(d->phase==PH_OUT) {
		out=CLAMP((d->t-d->delay)/BURST_S,0,1);
		scale=d->planet?1-.5*ease_in_out(out):1+.35*ease_out(out);alpha=1-out;reveal=1-out;
	}
	if(alpha<=0) return;
	double x,y;dev_pos(d,s,&x,&y);
	double r=radius(d,k)*scale,sig=d->planet?1:.45+.55*d->strength;
	double bubble_r=(d->named?10+4*d->strength:5.5)*k*scale;
	if(m<1) {
		cairo_push_group(cr);
		bubble_body(cr,d,x,y,d->planet?bubble_r+(r-bubble_r)*m:r,sig,motion,k);
		cairo_pop_group_to_source(cr);cairo_paint_with_alpha(cr,alpha*(1-m));
	}
	if(d->planet && m>0) {
		cairo_push_group(cr);
		planet_body(cr,d,x,y,r*(.85+.15*m)*(1+d->sx),k);
		cairo_pop_group_to_source(cr);cairo_paint_with_alpha(cr,alpha*m);
	}
	if(d->named && d->name) draw_tag(cr,d,x,y,k,reveal,alpha);
	// A bubble bursts into shards; a planet only shrinks away.
	if(d->phase==PH_OUT && !d->planet) {
		double r0base=radius(d,k)*(1.1+.6*out);
		for(int i=0;i<6;i++) {
			double a=i/6.*2*G_PI+.3;
			cairo_move_to(cr,x+cos(a)*r0base,y+sin(a)*r0base);
			cairo_line_to(cr,x+cos(a)*(r0base+3*k),y+sin(a)*(r0base+3*k));
		}
		rgba(cr,BRIGHT,.8*(1-out));cairo_set_line_width(cr,1);cairo_stroke(cr);
	}
}

// Part 0 is the hull ticks; device i has its link at 1+2i and its body at 2+2i.
// Painting each part in its own small surface keeps a frame cheap on a
// large output.
guint map_devices_parts(const struct map_devices_scene *s,struct map_devices_rect *bounds,guint max) {
	guint n=devs?1+2*devs->len:1;
	double k=kscale(s);
	for(guint p=0;p<n && p<max;p++) {
		struct map_devices_rect r={0};
		if(p==0) {
			double R=(TICK_R+34*.3)*s->mothership_scale+3;
			if(presence>0) r=(struct map_devices_rect){s->mx-R,s->my-R,2*R,2*R};
		} else {
			const struct dev *d=g_ptr_array_index(devs,(p-1)/2);
			double x=0,y=0;
			if(d->placed) dev_pos(d,s,&x,&y);
			gboolean link=d->phase==PH_PROBE || (d->planet && d->connected && d->phase==PH_HERE && d->pulse>=0);
			if(d->placed && p%2 && link) {
				struct link l=link_of(d,s,k);
				double pad=4;
				r=(struct map_devices_rect){MIN(l.ax,l.bx)-pad,MIN(l.ay,l.by)-pad,fabs(l.bx-l.ax)+2*pad,fabs(l.by-l.ay)+2*pad};
			} else if(d->placed && !(p%2) && d->phase!=PH_PROBE && d->phase!=PH_WAIT) {
				double rad=radius(d,k)*1.35,ext=MAX(rad+9*k+2,rad*1.25+3*k+2);
				// A planet reaches further: its ring, a kick, the wave, the amber ring.
				if(d->planet) ext=MAX(ext,(PLANET_R*1.1+31)*k+3);
				r=join(around(x,y,ext),tag_box(d,x,y,k));
				r.x-=1;r.y-=1;r.width+=2;r.height+=2;
			}
		}
		bounds[p]=r;
	}
	return MIN(n,max);
}

void map_devices_draw_part(cairo_t *cr,const struct map_devices_scene *s,gboolean motion,guint part) {
	double k=kscale(s);
	if(part==0) {draw_ticks(cr,s,motion,k);return;}
	if(!devs || (part-1)/2>=devs->len) return;
	struct dev *d=g_ptr_array_index(devs,(part-1)/2);
	if(!d->placed) return;
	if(part%2) {
		struct link l=link_of(d,s,k);
		if(d->phase==PH_WAIT) return;
		if(d->phase==PH_PROBE) {draw_head(cr,l,ease_in_out(d->t),1,k);return;}
		// The dotted link shows only while a pulse runs on it.
		if(!motion || !d->planet || !d->connected || d->phase!=PH_HERE || d->pulse<0 || l.len<4) return;
		const double dash[2]={1.5,4};
		cairo_move_to(cr,l.ax,l.ay);cairo_line_to(cr,l.bx,l.by);
		cairo_set_dash(cr,dash,2,0);
		rgba(cr,DIM,.45*CLAMP(MIN(d->pulse,1-d->pulse)*6,0,1));cairo_set_line_width(cr,1);cairo_set_line_cap(cr,CAIRO_LINE_CAP_BUTT);
		cairo_stroke(cr);
		cairo_set_dash(cr,NULL,0,0);
		double p=ease_in_out(d->pulse);
		draw_head(cr,l,d->dir>0?p:1-p,d->dir,k);
	} else draw_dev(cr,d,s,motion,k);
}
