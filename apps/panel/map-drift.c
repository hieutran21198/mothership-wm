//go:build linux && cgo && panel

#include "map-drift.h"
#include <math.h>
#include <string.h>

// Personal space added around each painted box, and the push it earns.
#define DRIFT_MARGIN 18.0
#define DRIFT_PUSH 2.4
#define DRIFT_PUSH_MAX 46.0
#define DRIFT_ACCEL 10.0
#define DRIFT_BRAKE 42.0
#define DRIFT_TURN 2.6
#define DRIFT_GRAB_BRAKE .15
#define DRIFT_DOCK_SECONDS .45
enum { DRIFT_CANDIDATES=16 };

struct ship {
	char *name;
	enum map_drift_phase phase;
	double x,y,vx,vy,heading,dock_speed;
	double tx,ty,speed,leg; // waypoint, leg cruise speed and seconds left
	double boost;           // music multiplier on the cruise, 1 for none
	gboolean stasis;        // Cryosleep: brakes to a stop and stays there
	double t;               // summon/dismiss progress
	double effect_age;      // seconds of local effects since the jump started
	double ax,ay,cx,cy;     // summon/dismiss path start and bend; ends at tx,ty
	double edx,edy;         // inward direction at the jump edge
	gboolean jump;          // summoned from the edge (not recalled mid-dismiss)
	struct map_drift_box box;
};

static GPtrArray *ships;
static GRand *rng;
static struct map_drift_area last_area;
static gboolean have_area;
static double grab_brake_left=DRIFT_GRAB_BRAKE;
static gboolean docked;
static double flight=1;

static double flight_ease(void) { return flight*flight*(3-2*flight); }

static void ship_free(gpointer data) {
	struct ship *s=data;
	g_free(s->name);
	g_free(s);
}

static struct ship *find(const char *name) {
	for(guint i=0;ships && i<ships->len;i++) {
		struct ship *s=g_ptr_array_index(ships,i);
		if(g_strcmp0(s->name,name)==0) return s;
	}
	return NULL;
}

static struct ship *add(const char *name) {
	if(!ships) ships=g_ptr_array_new_with_free_func(ship_free);
	if(!rng) rng=g_rand_new();
	struct ship *s=g_new0(struct ship,1);
	s->name=g_strdup(name);
	s->tx=s->ty=NAN;
	s->box=(struct map_drift_box){16,16,16,16};
	g_ptr_array_add(ships,s);
	return s;
}

void map_drift_clear(void) {
	if(ships) g_ptr_array_set_size(ships,0);
	have_area=FALSE;
	grab_brake_left=DRIFT_GRAB_BRAKE;
	docked=FALSE;flight=1;
}

void map_drift_remove(const char *name) {
	struct ship *s=find(name);
	if(s) g_ptr_array_remove(ships,s);
}

void map_drift_set_docked(gboolean value,gboolean animate) {
	if(!animate) flight=value?0:1;
	if(docked==value) return;
	docked=value;
	if(!docked) return;
	for(guint i=0;ships && i<ships->len;) {
		struct ship *s=g_ptr_array_index(ships,i);
		if(s->phase==DRIFT_RETURN || (s->phase==DRIFT_RELEASE && s->jump && isnan(s->tx))) {
			g_ptr_array_remove_index(ships,i);
			continue;
		}
		s->dock_speed=hypot(s->vx,s->vy);
		s->phase=DRIFT_CRUISE;
		s->vx=s->vy=0;
		s->t=0;
		i++;
	}
}

gboolean map_drift_settling(void) { return docked && flight>0; }
double map_drift_engine_level(void) { return flight_ease(); }

gboolean map_drift_known(const char *name) { return find(name)!=NULL; }

void map_drift_place(const char *name,double x,double y) {
	struct ship *s=find(name);
	if(!s) s=add(name);
	s->phase=DRIFT_CRUISE;
	s->x=x;s->y=y;s->vx=s->vy=0;
	s->tx=s->ty=NAN;s->leg=0;
}

// A new Node is summoned: it jumps in at an edge once the next step knows
// the area and its free spot. A Node recreated while it is still leaving
// turns back from where it is, without a second jump.
void map_drift_release(const char *name) {
	struct ship *s=find(name);
	if(s && s->phase!=DRIFT_RETURN) return;
	gboolean recall=s!=NULL;
	if(!s) s=add(name);
	s->phase=DRIFT_RELEASE;
	s->t=s->effect_age=0;
	s->vx=s->vy=0;
	s->tx=s->ty=NAN;
	s->jump=!recall;
	s->ax=s->x;s->ay=s->y;
}

// A deleted Node is dismissed toward the nearest edge, chosen on the next step.
void map_drift_return(const char *name) {
	struct ship *s=find(name);
	if(!s || !*name || s->phase==DRIFT_RETURN) return;
	s->phase=DRIFT_RETURN;
	s->t=s->effect_age=0;
	s->ax=s->x;s->ay=s->y;
	s->tx=s->ty=NAN;
}

void map_drift_set_box(const char *name,struct map_drift_box box) {
	struct ship *s=find(name);
	if(s) s->box=box;
}
void map_drift_set_boost(const char *name,double boost) {
	struct ship *s=find(name);
	if(s) s->boost=boost;
}
void map_drift_set_stasis(const char *name,gboolean stasis) {
	struct ship *s=find(name);
	if(s) s->stasis=stasis;
}

static double ease_out(double t) { t=1-CLAMP(t,0,1); return 1-t*t*t; }
struct map_drift_return_frame map_drift_return_frame(double progress) {
	progress=CLAMP(progress,0,1);
	double travel=progress<.5?4*progress*progress*progress:1-pow(-2*progress+2,3)/2;
	return (struct map_drift_return_frame){travel,1-.62*travel,1-CLAMP((progress-.72)/.28,0,1)};
}

gboolean map_drift_pose(const char *name,struct map_drift_pose *pose) {
	struct ship *s=find(name);
	if(!s) return FALSE;
	double ease=flight_ease();
	double speed=hypot(s->vx,s->vy);
	if(docked) speed=s->dock_speed*ease;
	else if(flight<1) speed=MAX(speed,s->dock_speed*ease*(1-ease));
	*pose=(struct map_drift_pose){s->x,s->y,s->heading*ease,1,1,1,speed,s->t,s->phase,
		.streak=-1,.pulse=-1};
	gboolean placed=!isnan(s->tx);
	if(s->phase==DRIFT_RELEASE) {
		double sec=s->t*MAP_DRIFT_SUMMON_SECONDS;
		pose->alpha=!s->jump?1:placed?CLAMP(sec/(.06*MAP_DRIFT_SUMMON_SECONDS),0,1):0;
		pose->label_alpha=CLAMP((s->t-.8)/.2,0,1);
		pose->thrust=1-.8*s->t;
		if(placed && s->jump && s->effect_age<MAP_DRIFT_STREAK_SECONDS) {
			pose->streak=s->effect_age/MAP_DRIFT_STREAK_SECONDS;
			pose->edge_x=s->ax;pose->edge_y=s->ay;pose->edge_dx=s->edx;pose->edge_dy=s->edy;
		}
		if(placed && s->effect_age<MAP_DRIFT_PULSE_SECONDS) pose->pulse=s->effect_age/MAP_DRIFT_PULSE_SECONDS;
	} else if(s->phase==DRIFT_RETURN) {
		double sec=s->t*(MAP_DRIFT_DISMISS_SECONDS+MAP_DRIFT_STREAK_SECONDS);
		double u=MIN(1,sec/MAP_DRIFT_DISMISS_SECONDS);
		pose->label_alpha=1-CLAMP(sec/(.35*MAP_DRIFT_DISMISS_SECONDS),0,1);
		pose->alpha=u>=1?0:u>.94?(1-u)/.06:1;
		pose->thrust=.3+.7*u;
		if(placed && u>=1) {
			pose->streak=(sec-MAP_DRIFT_DISMISS_SECONDS)/MAP_DRIFT_STREAK_SECONDS;
			pose->edge_x=s->tx;pose->edge_y=s->ty;pose->edge_dx=s->edx;pose->edge_dy=s->edy;
		}
		if(placed && s->effect_age<MAP_DRIFT_PULSE_SECONDS) pose->pulse=s->effect_age/MAP_DRIFT_PULSE_SECONDS;
	}
	return TRUE;
}

GPtrArray *map_drift_returning(void) {
	GPtrArray *out=g_ptr_array_new();
	for(guint i=0;ships && i<ships->len;i++) {
		struct ship *s=g_ptr_array_index(ships,i);
		if(s->phase==DRIFT_RETURN) g_ptr_array_add(out,s->name);
	}
	return out;
}

struct rect { double l,t,r,b; };
static struct rect box_at(const struct ship *s,double x,double y,double pad) {
	return (struct rect){x-s->box.left-pad,y-s->box.top-pad,x+s->box.right+pad,y+s->box.bottom+pad};
}
// Positive when the rectangles are apart; negative is the shallower overlap.
static double rect_gap(struct rect a,struct rect b) {
	double gx=MAX(b.l-a.r,a.l-b.r),gy=MAX(b.t-a.b,a.t-b.b);
	return MAX(gx,gy);
}

static void bounds(const struct ship *s,struct map_drift_area a,double *x0,double *x1,double *y0,double *y1) {
	*x0=a.x+s->box.left;*x1=a.x+a.width-s->box.right;
	*y0=a.y+s->box.top;*y1=a.y+a.height-s->box.bottom;
	if(*x0>*x1) *x0=*x1=a.x+a.width*.5+(s->box.left-s->box.right)*.5;
	if(*y0>*y1) *y0=*y1=a.y+a.height*.5+(s->box.top-s->box.bottom)*.5;
}

// Best of several random points: far from every other ship and waypoint,
// outside the avoid rectangles, and a worthwhile leg from here.
static void pick_target(struct ship *s,struct map_drift_area a,double speed_scale,
		const struct map_drift_area *avoid,guint avoid_count) {
	double x0,x1,y0,y1,best=-INFINITY,diag=hypot(a.width,a.height);
	bounds(s,a,&x0,&x1,&y0,&y1);
	for(int c=0;c<DRIFT_CANDIDATES;c++) {
		double cx=g_rand_double_range(rng,x0,x1+1e-6),cy=g_rand_double_range(rng,y0,y1+1e-6);
		struct rect mine=box_at(s,cx,cy,0);
		double room=140;
		for(guint i=0;i<ships->len;i++) {
			const struct ship *o=g_ptr_array_index(ships,i);
			if(o==s || o->phase==DRIFT_RETURN) continue;
			room=MIN(room,rect_gap(mine,box_at(o,o->x,o->y,0)));
			if(!isnan(o->tx)) room=MIN(room,rect_gap(mine,box_at(o,o->tx,o->ty,0)));
		}
		for(guint i=0;i<avoid_count;i++) {
			struct rect r={avoid[i].x,avoid[i].y,avoid[i].x+avoid[i].width,avoid[i].y+avoid[i].height};
			if(rect_gap(mine,r)<DRIFT_MARGIN) room-=400;
		}
		double score=room+.25*MIN(hypot(cx-s->x,cy-s->y),diag*.5)+g_rand_double_range(rng,0,8);
		if(score>best) {best=score;s->tx=cx;s->ty=cy;}
	}
	double base=*s->name?22:13;
	s->speed=base*g_rand_double_range(rng,.7,1.3)*speed_scale;
	s->leg=hypot(s->tx-s->x,s->ty-s->y)/MAX(1,s->speed)*1.8+3;
}

static void push_from(double *ax,double *ay,struct rect me,struct rect them,double weight) {
	double ox=MIN(me.r,them.r)-MAX(me.l,them.l),oy=MIN(me.b,them.b)-MAX(me.t,them.t);
	if(ox<=0 || oy<=0) return;
	double dx=(me.l+me.r-them.l-them.r)*.5,dy=(me.t+me.b-them.t-them.b)*.5,len=hypot(dx,dy);
	if(len<.01) {dx=1;dy=0;len=1;}
	double push=MIN(DRIFT_PUSH_MAX,DRIFT_PUSH*MIN(ox,oy))*weight;
	*ax+=dx/len*push;*ay+=dy/len*push;
}

static void turn_to(struct ship *s,double dx,double dy,double dt) {
	if(hypot(dx,dy)<.5) return;
	double want=atan2(dx,-dy),diff=remainder(want-s->heading,2*G_PI);
	s->heading=remainder(s->heading+diff*MIN(1,dt*DRIFT_TURN),2*G_PI);
}

static void remap(struct map_drift_area a) {
	double sx=a.width/MAX(1,last_area.width),sy=a.height/MAX(1,last_area.height);
	for(guint i=0;i<ships->len;i++) {
		struct ship *s=g_ptr_array_index(ships,i);
		s->x=a.x+(s->x-last_area.x)*sx;s->y=a.y+(s->y-last_area.y)*sy;
		s->ax=a.x+(s->ax-last_area.x)*sx;s->ay=a.y+(s->ay-last_area.y)*sy;
		s->cx=a.x+(s->cx-last_area.x)*sx;s->cy=a.y+(s->cy-last_area.y)*sy;
		if(!isnan(s->tx)) {s->tx=a.x+(s->tx-last_area.x)*sx;s->ty=a.y+(s->ty-last_area.y)*sy;}
	}
}

static void update_area(struct map_drift_area area) {
	if(have_area && (area.x!=last_area.x || area.y!=last_area.y ||
			area.width!=last_area.width || area.height!=last_area.height)) remap(area);
	last_area=area;
	have_area=TRUE;
}

void map_drift_fit(struct map_drift_area area) {
	update_area(area);
	for(guint i=0;ships && i<ships->len;i++) {
		struct ship *s=g_ptr_array_index(ships,i);
		if(s->phase!=DRIFT_CRUISE) continue;
		double x0,x1,y0,y1;
		bounds(s,area,&x0,&x1,&y0,&y1);
		s->x=CLAMP(s->x,x0,x1);
		s->y=CLAMP(s->y,y0,y1);
	}
}

void map_drift_place_free(const char *name,struct map_drift_area area) {
	struct ship *s=find(name);
	if(!s) return;
	pick_target(s,area,1,NULL,0);
	s->x=s->tx;
	s->y=s->ty;
	s->tx=s->ty=NAN;
	s->leg=0;
}

static void cruise(struct ship *s,struct map_drift_area a,double dt,double speed_scale,gboolean held,
		const struct map_drift_area *avoid,guint avoid_count) {
	double x0,x1,y0,y1,ax=0,ay=0;
	bounds(s,a,&x0,&x1,&y0,&y1);
	s->leg-=dt;
	if(!held && (isnan(s->tx) || s->leg<=0 || hypot(s->tx-s->x,s->ty-s->y)<40))
		pick_target(s,a,speed_scale,avoid,avoid_count);
	double want_x=0,want_y=0,boost=held?1:MAX(1,s->boost);
	if(!held) {
		double dx=s->tx-s->x,dy=s->ty-s->y,len=MAX(1,hypot(dx,dy));
		want_x=dx/len*s->speed*boost;want_y=dy/len*s->speed*boost;
	}
	ax=(want_x-s->vx)*.9;ay=(want_y-s->vy)*.9;
	if(!held) {
		struct rect me=box_at(s,s->x,s->y,DRIFT_MARGIN*.5);
		for(guint i=0;i<ships->len;i++) {
			const struct ship *o=g_ptr_array_index(ships,i);
			if(o==s || o->phase==DRIFT_RETURN) continue;
			push_from(&ax,&ay,me,box_at(o,o->x,o->y,DRIFT_MARGIN*.5),1);
		}
		for(guint i=0;i<avoid_count;i++)
			push_from(&ax,&ay,me,(struct rect){avoid[i].x-DRIFT_MARGIN,avoid[i].y-DRIFT_MARGIN,
				avoid[i].x+avoid[i].width+DRIFT_MARGIN,avoid[i].y+avoid[i].height+DRIFT_MARGIN},1.4);
	}
	double limit=((held?DRIFT_BRAKE:DRIFT_ACCEL)*speed_scale+(held?0:DRIFT_PUSH_MAX*.5))*boost;
	double mag=hypot(ax,ay);
	if(mag>limit) {ax*=limit/mag;ay*=limit/mag;}
	s->vx+=ax*dt;s->vy+=ay*dt;
	double top=MAX(s->speed*boost,8*speed_scale)*1.4,speed=hypot(s->vx,s->vy);
	if(speed>top) {s->vx*=top/speed;s->vy*=top/speed;}
	if(held && speed<.6*speed_scale) s->vx=s->vy=0;
	s->x+=s->vx*dt;s->y+=s->vy*dt;
	if(s->x<x0 || s->x>x1) {s->x=CLAMP(s->x,x0,x1);s->vx*=-.3;}
	if(s->y<y0 || s->y>y1) {s->y=CLAMP(s->y,y0,y1);s->vy*=-.3;}
	if(hypot(s->vx,s->vy)>2*speed_scale) turn_to(s,s->vx,s->vy,dt);
}

static double bez(double a,double b,double c,double t) { return (1-t)*(1-t)*a+2*(1-t)*t*b+t*t*c; }
static double bez_slope(double a,double b,double c,double t) { return 2*(1-t)*(b-a)+2*t*(c-b); }

// Jump point just outside the roam area on its nearest top, left or right
// edge (never the bottom: the dock and Home guide sit there).
static void nearest_edge(struct map_drift_area a,double x,double y,double *ex,double *ey,double *dx,double *dy) {
	double left=x-a.x,right=a.x+a.width-x,top=y-a.y;
	if(top<=left && top<=right) {*ex=x;*ey=a.y-4;*dx=0;*dy=1;}
	else if(left<=right) {*ex=a.x-4;*ey=y;*dx=1;*dy=0;}
	else {*ex=a.x+a.width+4;*ey=y;*dx=-1;*dy=0;}
}

// Positive distance from a point to the nearest cruising ship's painted box.
static double clearance(const struct ship *self,double x,double y) {
	double m=INFINITY;
	for(guint i=0;i<ships->len;i++) {
		const struct ship *o=g_ptr_array_index(ships,i);
		if(o==self || o->phase!=DRIFT_CRUISE) continue;
		struct rect r=box_at(o,o->x,o->y,0);
		m=MIN(m,MAX(MAX(r.l-x,x-r.r),MAX(r.t-y,y-r.b)));
	}
	return m;
}

// Bend the path around the fleet: of a few control points, keep the one
// whose curve stays furthest from other ships, preferring a straight path.
static void bend_around(struct ship *s) {
	double mx=(s->ax+s->tx)*.5,my=(s->ay+s->ty)*.5,len=MAX(1,hypot(s->tx-s->ax,s->ty-s->ay));
	double nx=-(s->ty-s->ay)/len,ny=(s->tx-s->ax)/len,best=-INFINITY;
	const double bends[]={0,-.2,.2,-.4,.4};
	s->cx=mx;s->cy=my;
	for(unsigned k=0;k<G_N_ELEMENTS(bends);k++) {
		double cx=mx+nx*len*bends[k],cy=my+ny*len*bends[k],m=INFINITY;
		for(int i=1;i<10;i++) {
			double t=i/10.;
			m=MIN(m,clearance(s,bez(s->ax,cx,s->tx,t),bez(s->ay,cy,s->ty,t)));
		}
		double score=MIN(m,50)-fabs(bends[k])*25;
		if(score>best) {best=score;s->cx=cx;s->cy=cy;}
	}
}

void map_drift_step(struct map_drift_area area,double dt,double speed_scale,
		const char *held,gboolean window_grab,const struct map_drift_area *avoid,guint avoid_count) {
	if(!ships || dt<=0) return;
	if(docked) {
		flight=MAX(0,flight-dt/DRIFT_DOCK_SECONDS);
		return;
	}
	update_area(area);
	if(flight<1) {
		flight=MIN(1,flight+dt/DRIFT_DOCK_SECONDS);
		dt*=flight_ease();
	}
	if(!window_grab) grab_brake_left=DRIFT_GRAB_BRAKE;
	double brake_dt=MIN(dt,grab_brake_left);
	double brake_scale=grab_brake_left>0?1-brake_dt/grab_brake_left:0;
	for(guint i=0;i<ships->len;) {
		struct ship *s=g_ptr_array_index(ships,i);
		// Keep each ship at its current pose. Jump trails and comms pulses
		// that already started have their own clock.
		if(window_grab && s->phase==DRIFT_CRUISE) {
			if(brake_dt>0) {
				double x0,x1,y0,y1;
				bounds(s,area,&x0,&x1,&y0,&y1);
				double travel=brake_dt*(1+brake_scale)*.5;
				s->x=CLAMP(s->x+s->vx*travel,x0,x1);
				s->y=CLAMP(s->y+s->vy*travel,y0,y1);
			}
			s->vx*=brake_scale;
			s->vy*=brake_scale;
			i++;
			continue;
		}
		if(window_grab && (s->phase==DRIFT_RELEASE ||
				(s->phase==DRIFT_RETURN && s->t*(MAP_DRIFT_DISMISS_SECONDS+MAP_DRIFT_STREAK_SECONDS)<MAP_DRIFT_DISMISS_SECONDS))) {
			if(!isnan(s->tx)) s->effect_age+=dt;
			s->vx=s->vy=0;
			i++;
			continue;
		}
		if(s->phase!=DRIFT_CRUISE) s->effect_age+=dt;
		if(s->phase==DRIFT_RELEASE) {
			// Summon: jump in at the edge nearest the free spot, then glide
			// there fast and slowing (cubic ease-out).
			if(isnan(s->tx)) {
				pick_target(s,area,speed_scale,avoid,avoid_count);
				if(s->jump) {
					nearest_edge(area,s->tx,s->ty,&s->ax,&s->ay,&s->edx,&s->edy);
					s->x=s->ax;s->y=s->ay;
				} else {s->ax=s->x;s->ay=s->y;}
				bend_around(s);
				s->heading=atan2(s->cx-s->ax,-(s->cy-s->ay));
			}
			s->t=MIN(1,s->t+dt/MAP_DRIFT_SUMMON_SECONDS);
			double k=ease_out(s->t),rest=1-s->t,rate=3*rest*rest/MAP_DRIFT_SUMMON_SECONDS;
			double gx=bez_slope(s->ax,s->cx,s->tx,k),gy=bez_slope(s->ay,s->cy,s->ty,k);
			s->x=bez(s->ax,s->cx,s->tx,k);s->y=bez(s->ay,s->cy,s->ty,k);
			// Velocity follows the eased path, so cruising picks it up.
			s->vx=gx*rate;s->vy=gy*rate;
			if(hypot(gx,gy)>.5) s->heading=atan2(gx,-gy);
			if(s->t>=1) {s->phase=DRIFT_CRUISE;s->t=0;s->leg=0;}
		} else if(s->phase==DRIFT_RETURN) {
			// Dismiss: turn to the nearest edge, speed up (cubic ease-in), jump
			// out, then hold invisible while the streak fades.
			if(isnan(s->tx)) {
				nearest_edge(area,s->ax,s->ay,&s->tx,&s->ty,&s->edx,&s->edy);
				bend_around(s);
			}
			double total=MAP_DRIFT_DISMISS_SECONDS+MAP_DRIFT_STREAK_SECONDS;
			s->t=MIN(1,s->t+dt/total);
			double u=MIN(1,s->t*total/MAP_DRIFT_DISMISS_SECONDS),k=u*u*u;
			double gx=bez_slope(s->ax,s->cx,s->tx,k),gy=bez_slope(s->ay,s->cy,s->ty,k);
			double nx=bez(s->ax,s->cx,s->tx,k),ny=bez(s->ay,s->cy,s->ty,k);
			s->vx=(nx-s->x)/dt;s->vy=(ny-s->y)/dt;
			s->x=nx;s->y=ny;
			turn_to(s,gx,gy,dt*3);
			if(s->t>=1) {g_ptr_array_remove_index(ships,i);continue;}
		} else {
			gboolean hold=s->stasis || (held && (g_strcmp0(s->name,held)==0 || !*s->name));
			cruise(s,area,dt,speed_scale,hold,avoid,avoid_count);
		}
		i++;
	}
	if(window_grab) grab_brake_left-=brake_dt;
}
