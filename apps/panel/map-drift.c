//go:build linux && cgo && panel

#include "map-drift.h"
#include <math.h>
#include <string.h>

#define DRIFT_RELEASE_S 1.6
#define DRIFT_RETURN_S 1.25
// Personal space added around each painted box, and the push it earns.
#define DRIFT_MARGIN 18.0
#define DRIFT_PUSH 2.4
#define DRIFT_PUSH_MAX 46.0
#define DRIFT_ACCEL 10.0
#define DRIFT_BRAKE 42.0
#define DRIFT_TURN 2.6
enum { DRIFT_CANDIDATES=16 };

struct ship {
	char *name;
	enum map_drift_phase phase;
	double x,y,vx,vy,heading;
	double tx,ty,speed,leg; // waypoint, leg cruise speed and seconds left
	double boost;           // music multiplier on the cruise, 1 for none
	double t,fx,fy;         // release/return progress and return start
	struct map_drift_box box;
};

static GPtrArray *ships;
static GRand *rng;
static struct map_drift_area last_area;
static gboolean have_area;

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
}

gboolean map_drift_known(const char *name) { return find(name)!=NULL; }

void map_drift_place(const char *name,double x,double y) {
	struct ship *s=find(name);
	if(!s) s=add(name);
	s->phase=DRIFT_CRUISE;
	s->x=x;s->y=y;s->vx=s->vy=0;
	s->tx=s->ty=NAN;s->leg=0;
}

// A Node launches from Mothership's live position.
void map_drift_release(const char *name) {
	struct ship *s=find(name);
	if(s && s->phase!=DRIFT_RETURN) return;
	if(!s) s=add(name);
	struct ship *mother=find("");
	s->phase=DRIFT_RELEASE;
	s->t=0;
	s->vx=s->vy=0;
	s->tx=s->ty=NAN;
	if(mother) {s->x=mother->x;s->y=mother->y;}
}

void map_drift_return(const char *name) {
	struct ship *s=find(name);
	if(!s || !*name || s->phase==DRIFT_RETURN) return;
	s->phase=DRIFT_RETURN;
	s->t=0;
	s->fx=s->x;s->fy=s->y;
}

void map_drift_set_box(const char *name,struct map_drift_box box) {
	struct ship *s=find(name);
	if(s) s->box=box;
}
void map_drift_set_boost(const char *name,double boost) {
	struct ship *s=find(name);
	if(s) s->boost=boost;
}

static double ease_out(double t) { t=1-CLAMP(t,0,1); return 1-t*t*t; }
static double ease_in_out(double t) {
	t=CLAMP(t,0,1);
	return t<.5?4*t*t*t:1-pow(-2*t+2,3)/2;
}

gboolean map_drift_pose(const char *name,struct map_drift_pose *pose) {
	struct ship *s=find(name);
	if(!s) return FALSE;
	*pose=(struct map_drift_pose){s->x,s->y,s->heading,1,1,1,hypot(s->vx,s->vy),s->t,s->phase};
	if(s->phase==DRIFT_RELEASE) {
		pose->scale=.35+.65*ease_out(s->t);
		pose->alpha=CLAMP(s->t*5,0,1);
		pose->label_alpha=CLAMP((s->t-.5)/.5,0,1);
	} else if(s->phase==DRIFT_RETURN) {
		pose->scale=1-.62*ease_in_out(s->t);
		pose->alpha=1-CLAMP((s->t-.72)/.28,0,1);
		pose->label_alpha=1-CLAMP(s->t/.3,0,1);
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
		s->fx=a.x+(s->fx-last_area.x)*sx;s->fy=a.y+(s->fy-last_area.y)*sy;
		if(!isnan(s->tx)) {s->tx=a.x+(s->tx-last_area.x)*sx;s->ty=a.y+(s->ty-last_area.y)*sy;}
	}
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

void map_drift_step(struct map_drift_area area,double dt,double speed_scale,
		const char *held,const struct map_drift_area *avoid,guint avoid_count) {
	if(!ships || dt<=0) return;
	if(have_area && (area.x!=last_area.x || area.y!=last_area.y ||
			area.width!=last_area.width || area.height!=last_area.height)) remap(area);
	last_area=area;have_area=TRUE;
	struct ship *mother=find("");
	double mx=mother?mother->x:area.x+area.width*.5,my=mother?mother->y:area.y+area.height*.5;
	for(guint i=0;i<ships->len;) {
		struct ship *s=g_ptr_array_index(ships,i);
		if(s->phase==DRIFT_RELEASE) {
			if(isnan(s->tx)) pick_target(s,area,speed_scale,avoid,avoid_count);
			s->t=MIN(1,s->t+dt/DRIFT_RELEASE_S);
			double k=ease_out(s->t),rest=1-s->t;
			s->x=mx+(s->tx-mx)*k;s->y=my+(s->ty-my)*k;
			// Derivative of the ease-out, so cruising picks up the same velocity.
			s->vx=(s->tx-mx)*3*rest*rest/DRIFT_RELEASE_S;s->vy=(s->ty-my)*3*rest*rest/DRIFT_RELEASE_S;
			s->heading=atan2(s->tx-mx,-(s->ty-my));
			if(s->t>=1) {s->phase=DRIFT_CRUISE;s->t=0;s->leg=0;}
		} else if(s->phase==DRIFT_RETURN) {
			s->t=MIN(1,s->t+dt/DRIFT_RETURN_S);
			double k=ease_in_out(s->t);
			turn_to(s,mx-s->x,my-s->y,dt*2);
			s->x=s->fx+(mx-s->fx)*k;s->y=s->fy+(my-s->fy)*k;
			if(s->t>=1) {g_ptr_array_remove_index(ships,i);continue;}
		} else {
			gboolean hold=held && (g_strcmp0(s->name,held)==0 || !*s->name);
			cruise(s,area,dt,speed_scale,hold,avoid,avoid_count);
		}
		i++;
	}
}
