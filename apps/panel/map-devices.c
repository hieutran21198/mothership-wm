//go:build linux && cgo && panel

#include "map-devices.h"
#include "shell-type.h"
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
#define TICK_R 24.
enum { MAX_PINGS=8 };
#define PLANET_R 18.
#define POP_S .3
#define BURST_S .28
#define MORPH_S .45
#define BURST_STAGGER .07
#define PULSE_EVERY 3.
#define PULSE_SPEED 420.
#define PROBE_SPEED 700.
#define RING_TILT (-.32)
#define MOTHER_GAP 21.
// A connected planet turns (SPIN_S a turn) and has a small moon (MOON_S a
// turn). A damped spring kicks it when a pulse lands or leaves; a small wave
// spreads on landing.
#define SPIN_S 8.
#define MOON_S 5.5
#define MOON_GAP 15.
#define MOON_R 2.6
#define ALIVE_S .4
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
	double pulse,next;      // pulse progress (<0 idle) and its next start
	int dir;
	double flash,name_w;
	double spin,moon,alive; // surface and moon angles; alive 0..1 eases with connection
	double sx,sv,wave;      // spring offset of the scale and its speed; wave age (<0 none)
};

static GPtrArray *devs;
static GHashTable *spots; // device path -> double[2], a planet's spot for the session
static double clock_s,presence,next_ping,spin; // presence: 0..1 while scanning, for the hull ticks
static double pings[MAX_PINGS],ping_prev[MAX_PINGS];
static guint ping_count;
static gboolean scanning,primed;
static PangoFontDescription *font;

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
static struct map_devices_rect dev_box(const struct dev *d,double x,double y,double k) {
	double r=radius(d,k),w=MAX(r+(d->planet?(MOON_GAP+MOON_R+1)*k:0),d->named?d->name_w/2+2:0);
	double below=d->named?r+(d->planet?7:4)*k+13:r+4*k;
	return (struct map_devices_rect){x-w,y-r-4*k,2*w,r+4*k+below};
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
}
static void update(struct dev *d,const struct bt_device *b) {
	if(g_strcmp0(d->name,b->name)) {
		g_free(d->name);d->name=g_strdup(b->name);
		d->name_w=g_utf8_strlen(d->name,-1)*5.6;
	}
	d->named=b->named || b->paired;
	d->glyph=d->named?systems_bt_glyph(b->icon):NULL;
	d->battery=b->battery;
	d->busy=b->busy;
	if(d->connected!=b->connected) {
		d->pulse=-1;
		d->dir=1;
		d->next=clock_s;
		if(!b->connected) {
			d->flash=0;
			if(d->planet && d->phase==PH_PROBE) {d->phase=PH_IN;d->t=0;}
		}
		d->connected=b->connected;
	}
	d->target=signal_of(b);
}
static void enter(const struct bt_device *b,gboolean planet,gboolean motion) {
	struct dev *d=g_new0(struct dev,1);
	d->path=g_strdup(b->path);
	update(d,b);
	d->strength=d->target;
	d->planet=planet;
	d->morph=planet?1:0;
	d->pulse=-1;d->dir=1;
	// Planets start out of step, at a stable fraction of the period.
	d->next=clock_s+PULSE_EVERY*(.25+(g_str_hash(b->path)%1000)/1333.);
	d->spin=(g_str_hash(b->path)%628)/100.;
	d->moon=(g_str_hash(b->path)/628%628)/100.;
	d->alive=d->connected && (!primed || !motion)?1:0;
	d->wave=-1;
	// A scan can show a disconnected planet without an arrival probe.
	if(!primed || !motion) d->phase=PH_HERE;
	else if(!planet) d->phase=PH_WAIT;
	else d->phase=d->connected?PH_PROBE:PH_IN;
	g_ptr_array_add(devs,d);
}
// A device paired from its bubble becomes a planet where it stands.
static void become_planet(struct dev *d,gboolean motion) {
	d->planet=TRUE;
	d->morph=motion?0:1;
	d->flash=motion?1:0;
	d->pulse=motion && d->connected && d->phase==PH_HERE?0:-1;d->dir=1;
	if(!d->connected && (d->phase==PH_WAIT || d->phase==PH_PROBE)) {
		d->phase=PH_IN;d->t=0;
	}
	d->next=clock_s+PULSE_EVERY;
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
		update(d,b);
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
	return (struct link){s->mx+ux*MOTHER_GAP*k,s->my+uy*MOTHER_GAP*k,x-ux*(r+5*k),y-uy*(r+5*k),len-MOTHER_GAP*k-r-5*k};
}

void map_devices_step(double dt,const struct map_devices_scene *s) {
	if(!devs) return;
	double k=kscale(s);
	clock_s+=dt;
	presence=scanning?MIN(1,presence+dt/SCAN_OPEN_S):MAX(0,presence-dt/SCAN_CLOSE_S);
	spin+=dt*1.2;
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
			gboolean live=d->connected && d->phase!=PH_OUT;
			d->alive=live?MIN(1,d->alive+dt/ALIVE_S):MAX(0,d->alive-dt/ALIVE_S);
			if(d->alive>0) {
				d->spin=fmod(d->spin+dt*2*G_PI/SPIN_S*d->alive,2*G_PI);
				d->moon=fmod(d->moon+dt*2*G_PI/MOON_S*d->alive,2*G_PI);
			}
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
			if(d->pulse<0 && clock_s>=d->next) {
				d->pulse=0;d->next=clock_s+PULSE_EVERY;
				if(d->dir<0) d->sv-=KICK_OUT; // sending one back: a small squeeze
			}
			if(d->pulse>=0) {
				struct link l=link_of(d,s,k);
				d->pulse+=dt/MAX(.45,l.len/(PULSE_SPEED*k));
				if(d->pulse>=1) {
					if(d->dir>0) {d->flash=1;d->sv+=KICK_IN;d->wave=0;}
					d->pulse=-1;d->dir=-d->dir;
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
		d->alive=d->planet && d->connected?1:0;
		d->sx=d->sv=0;d->wave=-1;
	}
}

gboolean map_devices_visible(void) {return scanning || presence>0 || ping_count || (devs && devs->len);}
gboolean map_devices_animating(void) {
	if(scanning || presence>0 || ping_count) return TRUE;
	for(guint i=0;devs && i<devs->len;i++) {
		const struct dev *d=g_ptr_array_index(devs,i);
		if(d->phase!=PH_HERE || !d->planet || d->connected || d->morph<1 || d->flash>.02 || d->alive>0 || d->sx!=0 || d->wave>=0) return TRUE;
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
		double label=y+r+(d->planet?7:4)*k;
		if(hypot(px-x,py-y)>r*(d->planet?MAX(1,1+d->sx):1)+1 &&
				!(d->named && fabs(px-x)<=d->name_w*.5 && py>=label && py<=label+13)) continue;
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
#define AMBER 0xf2c14e
static double ease_out(double t) {t=CLAMP(t,0,1);return 1-pow(1-t,3);}
static double ease_in_out(double t) {t=CLAMP(t,0,1);return t<.5?4*t*t*t:1-pow(-2*t+2,3)/2;}
static double ease_back(double t) {t=CLAMP(t,0,1);double c=1.7;return 1+(c+1)*pow(t-1,3)+c*pow(t-1,2);}

// Transponder ticks: four short arcs round the hull that turn slowly, and a
// flash ring as each ping leaves.
static void draw_ticks(cairo_t *cr,const struct map_devices_scene *s,gboolean motion,double k) {
	if(presence<=0) return;
	double x=s->mx,y=s->my,a0=motion?spin:0,R=TICK_R*k;
	cairo_save(cr);
	cairo_push_group(cr);
	for(int i=0;i<4;i++) {
		double a=a0+i*G_PI/2;
		cairo_new_sub_path(cr);cairo_arc(cr,x,y,R,a-.22,a+.22);
	}
	rgba(cr,BRIGHT,.85);cairo_set_line_width(cr,1.3);cairo_set_line_cap(cr,CAIRO_LINE_CAP_ROUND);cairo_stroke(cr);
	for(guint i=0;motion && i<ping_count;i++) {
		if(pings[i]>=34*k) continue;
		cairo_new_sub_path(cr);cairo_arc(cr,x,y,20*k+pings[i]*.3,0,2*G_PI);
		rgba(cr,BRIGHT,.8*(1-pings[i]/(34*k)));cairo_set_line_width(cr,1.4);cairo_stroke(cr);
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
	int bat=d->battery;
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
	rgba(cr,bat<=20?AMBER:DIM,.95);cairo_stroke(cr);
}
// The moon rides a wider tilted orbit; on the far half it is dim and the
// disc covers it.
static void moon_at(const struct dev *d,double x,double y,double r,double k,double tilt,double *mx,double *my) {
	double rx=r+MOON_GAP*k,ry=rx*.3,ex=cos(d->moon)*rx,ey=sin(d->moon)*ry;
	*mx=x+ex*cos(tilt)-ey*sin(tilt);
	*my=y+ex*sin(tilt)+ey*cos(tilt);
}
static void draw_moon(cairo_t *cr,double x,double y,double k,double a) {
	double R=MOON_R*k;
	cairo_pattern_t *g=cairo_pattern_create_radial(x-.8*k,y-.8*k,.2*k,x,y,R);
	cairo_pattern_add_color_stop_rgba(g,0,.86,.80,1,a);
	cairo_pattern_add_color_stop_rgba(g,1,.70,.56,1,a*.7);
	cairo_new_sub_path(cr);cairo_arc(cr,x,y,R,0,2*G_PI);
	cairo_set_source(cr,g);cairo_fill_preserve(cr);
	cairo_pattern_destroy(g);
	cairo_set_source_rgba(cr,5/255.,12/255.,16/255.,.8*a);cairo_set_line_width(cr,.8);cairo_stroke(cr);
}
static void planet_body(cairo_t *cr,const struct dev *d,double x,double y,double r,double k) {
	double tilt=RING_TILT+1.4*d->sx,mx=0,my=0;
	gboolean moon=d->alive>0,front=sin(d->moon)>0;
	if(moon) moon_at(d,x,y,r,k,tilt,&mx,&my);
	if(moon && !front) draw_moon(cr,mx,my,k,.6*d->alive);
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
	// Surface bands follow the ring tilt. Spots ride the turning surface:
	// they enter at the left limb, flatten toward the edges and leave at the
	// right limb.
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
	if(moon && front) draw_moon(cr,mx,my,k,d->alive);
	if(d->wave>=0) {
		cairo_new_sub_path(cr);cairo_arc(cr,x,y,r+3*k+16*k*ease_out(d->wave),0,2*G_PI);
		rgba(cr,BRIGHT,.55*(1-d->wave));cairo_set_line_width(cr,1.2*(1-d->wave)+.3);cairo_stroke(cr);
	}
}

static void draw_name(cairo_t *cr,struct dev *d,const double *ink,double x,double y,double a) {
	if(!font) font=shell_font_description(shell_font_family(),10,PANGO_WEIGHT_NORMAL);
	PangoLayout *l=pango_cairo_create_layout(cr);
	pango_layout_set_font_description(l,font);
	g_autofree char *text=d->busy && !d->planet?g_strdup_printf("%s · pairing",d->name):g_strdup(d->name);
	pango_layout_set_text(l,text,-1);
	int w,h;pango_layout_get_pixel_size(l,&w,&h);
	d->name_w=w;
	cairo_set_source_rgba(cr,ink[0],ink[1],ink[2],a);
	cairo_move_to(cr,x-w/2.,y);
	pango_cairo_show_layout(cr,l);
	g_object_unref(l);
}

static void draw_dev(cairo_t *cr,struct dev *d,const struct map_devices_scene *s,gboolean motion,double k) {
	if(d->phase==PH_PROBE || d->phase==PH_WAIT) return;
	double scale=1,alpha=1,out=0,m=d->planet?d->morph:0;
	if(d->phase==PH_IN) {scale=d->planet?.6+.4*ease_out(d->t):ease_back(d->t);alpha=CLAMP(d->t*3,0,1);}
	if(d->phase==PH_OUT) {
		out=CLAMP((d->t-d->delay)/BURST_S,0,1);
		scale=d->planet?1-.5*ease_in_out(out):1+.35*ease_out(out);alpha=1-out;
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
	if(d->named && d->name) draw_name(cr,d,s->ink,x,y+radius(d,k)+(d->planet?7:4)*k,alpha*(d->planet?.85:.5+.45*sig));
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
			double R=MAX(TICK_R*k,20*k+34*k*.3)+3;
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
				double rad=radius(d,k)*1.35,half=MAX(rad+9*k+2,MAX(rad*1.25+3*k+2,d->name_w/2+4)),top=rad+6*k;
				// A planet reaches further: the moon's orbit, a kick, the wave.
				if(d->planet) {double ext=(PLANET_R*1.15+19)*k+3;half=MAX(half,ext);top=MAX(top,ext);}
				r=(struct map_devices_rect){x-half,y-top,2*half,top+rad+7*k+18};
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
