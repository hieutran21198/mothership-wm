//go:build linux && cgo && panel

#include "../../internal/shellpaint/paint.h"
#include "home-panel.h"
#include "analog-button.h"
#include "fcitx-bus.h"
#include "media-player.h"
#include "shell-type.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

struct point { double x,y; };
static GtkWidget *dock,*rail,*telemetry,*health_lamp,*node_readout,*buttons[HOME_ACTIONS];
static void (*on_action)(enum home_action);
static int output,node_output,home_left,home_media;
// One dock serves Home and the active Node. Each mode has a target shape;
// the drawn shape blends between them, then toward any changed target.
struct dock_shape { double w,wing,tray,face,gap,inset,tel_x,tel_w,tel_a,status,rise,lane_x,lane_w; };
static struct dock_shape home_shape,node_shape,shape_from,drawn;
static double mode_pos,mode_target;
static double shape_k=1;
static gint64 mode_last,shape_start;
// The gap under the dock glides on its own clock: a maximized window drops
// the dock to the output edge without disturbing the settled face.
static int gap_target,drawn_gap;
static double gap_from,gap_now,gap_k=1;
static gint64 gap_start;
static guint morph_tick;
static gboolean home_shown,node_shown,node_ready,ever_shown;
static int drawn_x,drawn_w,drawn_wing,drawn_tray,drawn_rise,drawn_bell_center;
static gboolean node_divider;
static GtkWidget *node_left[3],*node_right[3];
static void (*on_settled)(void),(*on_resize_cb)(void);
static int home_cpu=-1, cores[256], ncpu;
static double home_ram_used,ram_total,down,up;
// Inside a Node the telemetry shows that Node's reactor instead of the host
// CPU and RAM (node-reactors.md#readings); network, power and clock stay host.
static gboolean node_reactor;
static double node_cpu=-1,node_ram;
static double rx_history[20],tx_history[20];
static int nnet;
static gboolean network_known;
enum health_level { HEALTH_UNKNOWN, HEALTH_NORMAL, HEALTH_WARNING, HEALTH_CRITICAL };
enum { HEALTH_MIN_WIDTH=156, HEALTH_SPAN=37, HEALTH_LAMP_SIZE=28 };
static enum health_level health;
static guint health_tick_id;
static gint64 health_started,health_last_frame;
static double health_phase;
static char clock_label[8]="--:--",date_label[8]="--/--",day_label[48];
// Flat analog openers below the telemetry ink: the readings paint over them.
static GtkWidget *readout_openers[HOME_READOUTS];
static void (*on_readout)(enum home_readout);
static int readout_center[HOME_READOUTS]={-1,-1,-1,-1};
// PWR: battery cells after NET while a system battery is present.
enum { POWER_COLUMN=72, POWER_CELLS=5, POWER_RING_US=650000, POWER_FLASH_MS=1200 };
static gboolean power_present;
static int power_percent=-1,power_charge,power_flash=-1;
static guint power_flash_timer,power_ring_tick;
static gint64 power_ring_start;
static double power_ring=-1;
// Status slot: up to two painted items and, on Home only, a Systems opener
// under the paint. Accessible names come with the post.
enum { STATUS_ITEMS=2, STATUS_SLOT_WIDTH=84, STATUS_RING_US=650000 };
static GtkWidget *status_paint,*status_opener;
static char status_label[STATUS_ITEMS][16],status_app[STATUS_ITEMS][96];
static int status_count;
static gint64 status_ring_start;
static double status_ring=-1;
static guint status_ring_tick;
static void (*on_status)(void),(*on_status_changed)(void);
// Input method keycap between NET and the time, only while Fcitx reports a
// method. Its opener sits under the paint on settled Home and in a settled
// Node with full telemetry; a click never takes keyboard focus.
enum { IME_KEY_WIDTH=28, IME_KEY_HEIGHT=20, IME_KEY_TOP=15, IME_PULSE_US=650000 };
static char ime_label[16];
static GtkWidget *ime_opener;
static gint64 ime_pulse_start;
static double ime_pulse=-1;
static guint ime_pulse_tick;
static GtkWidget *ime_pulse_widget;

static void ink(cairo_t *cr,unsigned rgb) {
	cairo_set_source_rgb(cr,((rgb>>16)&255)/255.,((rgb>>8)&255)/255.,(rgb&255)/255.);
}

// Polygon is clockwise in screen coordinates. Each offset vertex is the
// exact intersection of the two displaced edge lines, including shoulders.
static void contour(cairo_t *cr,const struct point *p,int n,double inset) {
	cairo_new_path(cr);
	for(int i=0;i<n;i++) {
		struct point a=p[(i+n-1)%n],b=p[i],c=p[(i+1)%n];
		double al=hypot(b.x-a.x,b.y-a.y),bl=hypot(c.x-b.x,c.y-b.y);
		struct point u={-(b.y-a.y)/al,(b.x-a.x)/al};
		struct point v={-(c.y-b.y)/bl,(c.x-b.x)/bl};
		double d=1+u.x*v.x+u.y*v.y;
		double x=b.x+inset*(u.x+v.x)/d,y=b.y+inset*(u.y+v.y)/d;
		if (!i) cairo_move_to(cr,x,y); else cairo_line_to(cr,x,y);
	}
	cairo_close_path(cr);
}

#define HOUSING_SEAM_INSET 3.6
#define ANALOG_BAY_FILL shell.glass

static void housing_strokes(cairo_t *cr,const struct point *p,int n,unsigned rim,unsigned seam) {
	contour(cr,p,n,.5);cairo_set_line_width(cr,1);ink(cr,rim);cairo_stroke(cr);
	contour(cr,p,n,HOUSING_SEAM_INSET);ink(cr,seam);cairo_stroke(cr);
}
static void housing(cairo_t *cr,const struct point *p,int n,unsigned fill,unsigned rim,unsigned seam) {
	contour(cr,p,n,.5);ink(cr,fill);cairo_fill(cr);
	housing_strokes(cr,p,n,rim,seam);
}

static void box(cairo_t *cr,double x,double y,double w,double h,int cut,unsigned fill,unsigned rim,unsigned seam) {
	if(w<=2*cut || h<=2*cut) return;
	struct point p[]={{x+cut,y},{x+w-cut,y},{x+w,y+cut},{x+w,y+h-cut},
		{x+w-cut,y+h},{x+cut,y+h},{x,y+h-cut},{x,y+cut}};
	housing(cr,p,G_N_ELEMENTS(p),fill,rim,seam);
}

void home_node_dock_face(cairo_t *cr,int w,int tray_x,int tray_width) {
	if(tray_x<25 || tray_width<30) return;
	int left=tray_x,right=tray_x+tray_width;
	if(shell.machined) {
		// One machined plate carries both wings and the bay. The readout sits in a
		// pocket milled one seam inside the bay, diagonals included.
		const struct shell_point plate[]={{13,10},{left-10,10},{left,0},{right,0},{right+10,10},
			{w-13,10},{w,23},{w,49},{w-13,62},{13,62},{0,49},{0,23}};
		const double seam=5,join=seam*(sqrt(2.)-1.),top=seam+1,floor=HOME_HEIGHT-seam-1;
		const double l=left-10+join,r=right+10-join;
		const struct shell_point pocket[]={{l+10,top},{r-10,top},{r,top+10},{r,floor-9},
			{r-9,floor},{l+9,floor},{l,floor-9},{l,top+10}};
		shell_metal(cr,plate,G_N_ELEMENTS(plate),NULL,0,shell.metal,0,0);
		shell_well(cr,pocket,G_N_ELEMENTS(pocket),shell.glass,FALSE,TRUE);
		return;
	}
	// The wings climb straight into the preview bay. One continuous
	// outline supplies both outside strokes; the bay is not a second box.
	struct point p[]={{13,10},{left-10,10},{left,0},{right,0},{right+10,10},
		{w-13,10},{w,23},{w,49},{w-13,62},{13,62},{0,49},{0,23}};
	cairo_save(cr);
	contour(cr,p,G_N_ELEMENTS(p),.5);cairo_clip(cr);
	ink(cr,shell.metal);cairo_paint(cr);
	// This opening belongs to the analog display, not the metal outline.
	// Keep its paint inside the chamfers and the existing housing seam.
	const double floor=HOME_HEIGHT-HOUSING_SEAM_INSET;
	const double join=HOUSING_SEAM_INSET*(sqrt(2.)-1.);
	const double top=HOUSING_SEAM_INSET+1.;
	const double l=left-10+join,r=right+10-join;
	const struct point recess[]={{l+10,top},{r-10,top},{r,top+10},{r,floor-9},
		{r-9,floor},{l+9,floor},{l,floor-9},{l,top+10}};
	cairo_save(cr);
	contour(cr,recess,G_N_ELEMENTS(recess),0.);
	cairo_clip(cr);
	ink(cr,ANALOG_BAY_FILL);cairo_paint(cr);

	// Paint a soft inward falloff along the actual contour, including
	// its diagonal cuts. This is shadow, not another border stroke.
	const double strength[]={.22,.15,.12,.12,.13,.13,.16,.18};
	for(size_t i=0;i<G_N_ELEMENTS(recess);i++) {
		struct point a=recess[i],b=recess[(i+1)%G_N_ELEMENTS(recess)];
		double dx=b.x-a.x,dy=b.y-a.y,length=hypot(dx,dy);
		double fade=i==0?4.:3.5;
		cairo_pattern_t *shade=cairo_pattern_create_linear(a.x,a.y,
			a.x-dy/length*fade,a.y+dx/length*fade);
		cairo_pattern_add_color_stop_rgba(shade,0,0,0,0,strength[i]);
		cairo_pattern_add_color_stop_rgba(shade,.45,0,0,0,strength[i]*.34);
		cairo_pattern_add_color_stop_rgba(shade,1,0,0,0,0);
		cairo_set_source(cr,shade);cairo_paint(cr);cairo_pattern_destroy(shade);
	}

	// A faint floor reflection stops before reaching the corners.
	cairo_translate(cr,(l+r)*.5,floor+1.);
	cairo_scale(cr,(r-l)*.37,5.);
	cairo_pattern_t *reflection=cairo_pattern_create_radial(0,0,0,0,0,1);
	shell_stop(reflection,0,shell_mix(shell.edge,shell.glass,.3),.08);
	shell_stop(reflection,1,shell_mix(shell.edge,shell.glass,.3),0);
	cairo_set_source(cr,reflection);cairo_paint(cr);cairo_pattern_destroy(reflection);
	cairo_restore(cr);
	cairo_restore(cr);
	housing_strokes(cr,p,G_N_ELEMENTS(p),shell.edge,shell.well);
}
static void paint_rail(GtkDrawingArea *a,cairo_t *cr,int w,int h,gpointer user) {
	(void)a;(void)h;(void)user;
	if(w<100 || drawn_wing<25) return;
	// Home and Node share this housing. Only a Node adds the divider between
	// its telemetry and preview lane, once it has left Home's shape.
	home_node_dock_face(cr,w,drawn_wing,drawn_tray);
	if(node_divider && home_dock_node_lane(NULL,NULL,NULL)) {
		const double x=lround(drawn.lane_x)-NODE_TELEMETRY_GAP/2+.5;
		ink(cr,shell_mix(shell.edge,shell.glass,.6));
		cairo_set_line_width(cr,1);
		cairo_move_to(cr,x,9);
		cairo_line_to(cr,x,HOME_HEIGHT-9);
		cairo_stroke(cr);
	}
}

static void text_at(cairo_t *cr,PangoLayout *l,double x,double y,const char *s,
		int size,PangoWeight weight,unsigned color) {
	PangoFontDescription *d=shell_font_description(NULL,size,weight);
	pango_layout_set_font_description(l,d);pango_font_description_free(d);
	pango_layout_set_text(l,s,-1);
	ink(cr,color);cairo_move_to(cr,x,y);pango_cairo_show_layout(cr,l);
}
static void text_aligned(cairo_t *cr,PangoLayout *l,double x,double y,const char *s,
		int size,PangoWeight weight,unsigned color,double anchor) {
	PangoFontDescription *d=shell_font_description(NULL,size,weight);
	pango_layout_set_font_description(l,d);pango_font_description_free(d);
	pango_layout_set_text(l,s,-1);
	int width=0;pango_layout_get_pixel_size(l,&width,NULL);
	ink(cr,color);cairo_move_to(cr,x-width*anchor,y);pango_cairo_show_layout(cr,l);
}
static void text_right(cairo_t *cr,PangoLayout *l,double x,double y,const char *s,
		int size,PangoWeight weight,unsigned color) {
	text_aligned(cr,l,x,y,s,size,weight,color,1);
}
static void text_center(cairo_t *cr,PangoLayout *l,double x,double y,const char *s,
		int size,PangoWeight weight,unsigned color) {
	text_aligned(cr,l,x,y,s,size,weight,color,.5);
}
static void fill(cairo_t *cr,double x,double y,double w,double h,unsigned rgb) {
	if(w<=0||h<=0) return;
	ink(cr,rgb);cairo_rectangle(cr,x,y,w,h);cairo_fill(cr);
}
static void path(cairo_t *cr,double x,double y,double x2,double y2) {
	cairo_move_to(cr,x,y);cairo_line_to(cr,x2,y2);
}
static void history(cairo_t *cr,const double *v,int n,double x,double y,double w,double h,double peak,unsigned color) {
	if(n<2) return;
	ink(cr,color);cairo_set_line_width(cr,1);
	for(int i=0;i<n;i++) {
		double px=x+i*w/(n-1),py=y+h*(1-v[i]/peak);
		if(i) cairo_line_to(cr,px,py);else cairo_move_to(cr,px,py);
	}
	cairo_stroke(cr);
}
static gboolean health_can_animate(GtkWidget *w) {
	gboolean allowed=TRUE;
	g_object_get(gtk_widget_get_settings(w),"gtk-enable-animations",&allowed,NULL);
	return gtk_widget_get_mapped(w) && health!=HEALTH_UNKNOWN && allowed;
}
static void paint_health(GtkDrawingArea *a,cairo_t *cr,int w,int h,gpointer user) {
	(void)a;(void)user;
	const unsigned colors[]={shell_mix(shell.edge,shell.text,.45),shell.ok,shell.warn,shell.danger};
	double x=w*.5,y=h*.5,r=13;
	unsigned rgb=colors[health];
	double red=((rgb>>16)&255)/255.,green=((rgb>>8)&255)/255.,blue=(rgb&255)/255.;
	cairo_arc(cr,x,y,r,0,2*G_PI);
	ink(cr,shell_mix(shell.well,shell.glass,.4));cairo_fill_preserve(cr);
	cairo_set_source_rgba(cr,red,green,blue,.82);cairo_set_line_width(cr,1);
	cairo_stroke(cr);
	// The state changes the tempo, not the outline or the apparent size.
	double u=(health_phase-.16)/.055,v=(health_phase-.33)/.066;
	double pulse=MAX(exp(-u*u),.68*exp(-v*v));
	double glow=r*(.80+.17*pulse);
	double strength=health==HEALTH_UNKNOWN?.55:.82+.15*pulse;
	cairo_pattern_t *p=cairo_pattern_create_radial(x,y,0,x,y,glow);
	cairo_pattern_add_color_stop_rgba(p,0,red,green,blue,strength);
	cairo_pattern_add_color_stop_rgba(p,.24,red,green,blue,strength*.79);
	cairo_pattern_add_color_stop_rgba(p,.55,red,green,blue,strength*.24);
	cairo_pattern_add_color_stop_rgba(p,1,red,green,blue,0);
	cairo_arc(cr,x,y,glow,0,2*G_PI);
	cairo_set_source(cr,p);cairo_fill(cr);cairo_pattern_destroy(p);
}
static gboolean health_tick(GtkWidget *w,GdkFrameClock *clock,gpointer data) {
	(void)data;
	if(!health_can_animate(w)) {
		health_tick_id=0;health_phase=0;
		gtk_widget_queue_draw(w);
		return G_SOURCE_REMOVE;
	}
	gint64 now=gdk_frame_clock_get_frame_time(clock);
	if(!health_started) health_started=now;
	if(now-health_last_frame>=33333) {
		static const gint64 period[]={1,2100000,1500000,1050000};
		health_last_frame=now;
		health_phase=(double)((now-health_started)%period[health])/period[health];
		gtk_widget_queue_draw(w);
	}
	return G_SOURCE_CONTINUE;
}
static void update_health_tick(GtkWidget *w,gpointer unused) {
	(void)unused;
	if(health_can_animate(w)) {
		if(!health_tick_id) {
			health_started=0;health_last_frame=0;
			health_tick_id=gtk_widget_add_tick_callback(w,health_tick,NULL,NULL);
		}
	} else {
		if(health_tick_id) gtk_widget_remove_tick_callback(w,health_tick_id);
		health_tick_id=0;health_phase=0;
		gtk_widget_queue_draw(w);
	}
}

// Full-width columns in telemetry px. Every column keeps the same gutter on
// both sides of its divider; the paint and the readout openers share them.
struct telemetry_columns { double health,cpu,cw,ram,rw,net,nw,pwr,ime,clock,right,gutter; };
static struct telemetry_columns telemetry_columns(int w) {
	const double edge=14,clock=58;
	// With the input method column present, tighten gaps before crowding the readings.
	const double gutter=*ime_label?CLAMP(12.-(NODE_TELEMETRY_PREFERRED_WIDTH-w)/16.,6.,12.):12.;
	const double column=2*gutter+1;
	const int health_span=w>=HEALTH_MIN_WIDTH?HEALTH_SPAN:0;
	const double ime=*ime_label?IME_KEY_WIDTH+column:0;
	const double pwr=power_present?POWER_COLUMN+column:0;
	struct telemetry_columns c={.gutter=gutter};
	c.health=health_span?edge+health_span-9:0;
	c.cpu=health_span?c.health+1+gutter:edge;
	c.right=w-edge;
	double space=MAX(30.,c.right-c.cpu-clock-3*column-ime-pwr);
	c.cw=floor(space*.29);c.rw=floor(space*.30);c.nw=space-c.cw-c.rw;
	c.ram=c.cpu+c.cw+column;
	c.net=c.ram+c.rw+column;
	c.pwr=pwr?c.net+c.nw+column:0;
	c.ime=ime?c.net+c.nw+column+pwr:0;
	c.clock=c.net+c.nw+column+pwr+ime;
	return c;
}
// The keycap: 4 px cuts, one inset stroke and the method's short label.
static void ime_keycap(cairo_t *cr,PangoLayout *l,double x,double y) {
	const double w=IME_KEY_WIDTH,h=IME_KEY_HEIGHT,cut=4;
	struct point p[]={{x+cut,y},{x+w-cut,y},{x+w,y+cut},{x+w,y+h-cut},
		{x+w-cut,y+h},{x+cut,y+h},{x,y+h-cut},{x,y+cut}};
	contour(cr,p,G_N_ELEMENTS(p),.5);
	shell_ink(cr,shell.header,.7);cairo_fill_preserve(cr);
	ink(cr,shell_mix(shell.edge,shell.glass,.4));cairo_set_line_width(cr,1);cairo_stroke(cr);
	text_center(cr,l,x+w/2,y+3,ime_label,11,PANGO_WEIGHT_BOLD,shell.text);
	if(ime_pulse>=0 && ime_pulse<1) {
		// One cyan ring when Fcitx reports a new method.
		cairo_arc(cr,x+w/2,y+h/2,4+16*ime_pulse,0,2*G_PI);
		shell_ink(cr,shell.focus,.85*(1-ime_pulse));
		cairo_set_line_width(cr,1.4);cairo_stroke(cr);
	}
}
// An opener covers its painted readout: the columns at full width, the
// rows when compact (NET from 165 px) and only the clock under 106 px.
static gboolean readout_target(int w,enum home_readout r,int *x,int *y,int *tw,int *th) {
	if(r==HOME_READOUT_POWER && (w<304 || !power_present)) return FALSE;
	if(w<106) {
		if(r!=HOME_READOUT_CLOCK || w<53) return FALSE;
		*x=(w-44)/2;*y=5;*tw=44;*th=38;
		return TRUE;
	}
	if(w<304) {
		const int left=6+(w>=HEALTH_MIN_WIDTH?HEALTH_SPAN:0),span=MIN(70,w-50-left);
		if(r==HOME_READOUT_CLOCK) {*x=w-48;*y=5;*tw=44;*th=38;return TRUE;}
		*x=left;*tw=span;
		if(r==HOME_READOUT_LOAD) {*y=3;*th=29;return span>=20;}
		*y=32;*th=15;
		return w>=165 && span>=20;
	}
	const struct telemetry_columns c=telemetry_columns(w);
	const double pad=6;
	double a=r==HOME_READOUT_LOAD?c.cpu:r==HOME_READOUT_NET?c.net:r==HOME_READOUT_POWER?c.pwr:c.clock;
	double b=r==HOME_READOUT_LOAD?c.ram+c.rw:r==HOME_READOUT_NET?c.net+c.nw:r==HOME_READOUT_POWER?c.pwr+POWER_COLUMN:c.right;
	*x=(int)floor(a-pad);*y=2;*tw=(int)ceil(b+pad)-*x;*th=46;
	return TRUE;
}

static double mix(double a,double b,double x) {return a+(b-a)*x;}

static unsigned mix_ink(unsigned a,unsigned b,double x) {
	unsigned result=0;
	for(unsigned shift=0;shift<24;shift+=8)
		result|=(unsigned)lround(mix((a>>shift)&255,(b>>shift)&255,x))<<shift;
	return result;
}

// The reserve colour stands apart from the readings: Classic's readings are
// light ink and take the pack warning; Atlas reads in amber, so it deepens.
static unsigned power_reserve_ink(void) {return shell.machined?shell_mix(shell.danger,shell.warn,.45):shell.warn;}
// PWR: five cells lit by level, the percentage, and a bolt or plug.
static void paint_power(cairo_t *cr,PangoLayout *l,double x,double y,unsigned label,unsigned value,unsigned signal) {
	char buf[16];
	gboolean reserve=power_charge==0 && power_percent>=0 && power_percent<=20;
	unsigned lit=reserve?power_reserve_ink():signal;
	if(power_flash>=0) {
		text_at(cr,l,x,y,"LIGHT",9,PANGO_WEIGHT_SEMIBOLD,label);
		g_snprintf(buf,sizeof buf,"%d%%",power_flash);
		text_right(cr,l,x+POWER_COLUMN,y,buf,9,PANGO_WEIGHT_MEDIUM,value);
		const int n=10;
		for(int i=0;i<n;i++) fill(cr,x+i*(POWER_COLUMN/(double)n),24,POWER_COLUMN/(double)n-1.5,12,
			(i+1)*10<=power_flash+4?signal:mix_ink(shell.well,signal,.2));
		return;
	}
	text_at(cr,l,x,y,"PWR",9,PANGO_WEIGHT_SEMIBOLD,label);
	if(power_percent>=0) g_snprintf(buf,sizeof buf,"%d%%",power_percent);else g_strlcpy(buf,"—",sizeof buf);
	text_right(cr,l,x+POWER_COLUMN,y,buf,9,PANGO_WEIGHT_MEDIUM,reserve?lit:value);
	const double cw=10,gap=2,top=24,h=12;
	for(int i=0;i<POWER_CELLS;i++) {
		gboolean on=power_charge==2 || power_percent>=(i+1)*20-10;
		struct point p[]={{x+i*(cw+gap)+1.5,top},{x+i*(cw+gap)+cw,top},{x+i*(cw+gap)+cw,top+h-1.5},
			{x+i*(cw+gap)+cw-1.5,top+h},{x+i*(cw+gap),top+h},{x+i*(cw+gap),top+1.5}};
		contour(cr,p,G_N_ELEMENTS(p),0);
		ink(cr,on?lit:mix_ink(shell.well,lit,.22));cairo_fill(cr);
	}
	double tip=x+POWER_CELLS*(cw+gap);
	fill(cr,tip,top+3.5,2,h-7,mix_ink(shell.well,lit,.5));
	double gx=tip+10,gy=top+h/2.;
	if(power_charge==1) {
		cairo_move_to(cr,gx+1.5,gy-6);cairo_line_to(cr,gx-3,gy+1);cairo_line_to(cr,gx,gy+1);
		cairo_line_to(cr,gx-1.5,gy+6);cairo_line_to(cr,gx+3,gy-1);cairo_line_to(cr,gx,gy-1);cairo_close_path(cr);
		ink(cr,lit);cairo_fill(cr);
	} else if(power_charge==2) {
		cairo_move_to(cr,gx-2.5,gy-6);cairo_line_to(cr,gx-2.5,gy-3);cairo_move_to(cr,gx+2.5,gy-6);cairo_line_to(cr,gx+2.5,gy-3);
		cairo_move_to(cr,gx-4,gy-3);cairo_line_to(cr,gx+4,gy-3);cairo_line_to(cr,gx+4,gy);cairo_arc(cr,gx,gy,4,0,G_PI);cairo_close_path(cr);
		cairo_move_to(cr,gx,gy+4);cairo_line_to(cr,gx,gy+6.5);
		ink(cr,lit);cairo_set_line_width(cr,1.2);cairo_stroke(cr);
	}
	if(power_ring>=0 && power_ring<1) {
		double cx=x+POWER_CELLS*(cw+gap)/2.,cy=top+h/2.;
		cairo_arc(cr,cx,cy,6+20*power_ring,0,2*G_PI);
		shell_ink(cr,power_reserve_ink(),.85*(1-power_ring));
		cairo_set_line_width(cr,1.4);cairo_stroke(cr);
	}
}

static void paint_telemetry(GtkDrawingArea *a,cairo_t *cr,int w,int h,gpointer user) {
	(void)a;(void)h;
	// The Node layer passes a non-NULL user; the dock shows it while morphing into a Node.
	const gboolean node=node_reactor && (user!=NULL || mode_target>0);
	const int cpu=node?(node_cpu>=0?(int)lround(node_cpu):-1):home_cpu;
	const double ram_used=node?node_ram:home_ram_used;
	PangoLayout *l=pango_cairo_create_layout(cr);
	char buf[80];
	unsigned label=shell.machined?shell.accent:shell.text,value=label,signal=shell.accent;
	if(w<106) {
		if(w>=53) text_at(cr,l,(w-34)/2.,10,clock_label,12,PANGO_WEIGHT_BOLD,value);
		if(w>=46) text_at(cr,l,(w-29)/2.,29,date_label,9,PANGO_WEIGHT_MEDIUM,label);
		g_object_unref(l);return;
	}
	int health_span=w>=HEALTH_MIN_WIDTH?HEALTH_SPAN:0;
	if(w<304) {
		if(cpu>=0) g_snprintf(buf,sizeof buf,"CPU %d%%",cpu); else g_strlcpy(buf,"CPU —",sizeof buf);
		text_at(cr,l,11+health_span,6,buf,9,PANGO_WEIGHT_SEMIBOLD,value);
		if(ram_total>0) g_snprintf(buf,sizeof buf,"RAM %.0f%%",100*ram_used/ram_total);else g_strlcpy(buf,"RAM —",sizeof buf);
		text_at(cr,l,11+health_span,20,buf,9,PANGO_WEIGHT_MEDIUM,label);
		if(w>=165) text_at(cr,l,11+health_span,34,network_known?"NET active":"NET —",9,PANGO_WEIGHT_MEDIUM,label);
		text_at(cr,l,w-43,9,clock_label,12,PANGO_WEIGHT_BOLD,value);
		text_at(cr,l,w-40,28,date_label,9,PANGO_WEIGHT_MEDIUM,label);
		g_object_unref(l);return;
	}
	// Columns fill their content width, so the readouts sit on one even rhythm.
	const struct telemetry_columns c=telemetry_columns(w);
	const double gutter=c.gutter,y=6;
	if(health_span) fill(cr,c.health,9,1,32,shell.edge);
	double x=c.cpu,right=c.right,cw=c.cw,rw=c.rw,nw=c.nw;
	text_at(cr,l,x,y,"CPU",9,PANGO_WEIGHT_SEMIBOLD,label);
	if(cpu>=0) g_snprintf(buf,sizeof buf,"%d%%",cpu);else g_strlcpy(buf,"—",sizeof buf);
	text_right(cr,l,x+cw,y,buf,9,PANGO_WEIGHT_MEDIUM,value);
	if((shell.machined || node) && cpu>=0) {
		int segments=MAX(1,(int)(cw/5.));
		for(int i=0;i<segments;i++)
			fill(cr,x+i*cw/segments,24,MAX(1.,cw/segments-1),12,
				i*100<cpu*segments?signal:mix_ink(shell.well,shell.accent,.22));
	}
	double pitch=ncpu?(cw+2)/ncpu:0;
	if(!shell.machined && !node && pitch>=3.) for(int i=0;i<ncpu;i++) {
		double bx=x+i*pitch,bw=pitch-2,by=23;
		fill(cr,bx,by,bw,16,shell.header);
		if(cores[i]>=0) {
			double amount=16*cores[i]/100.;
			fill(cr,bx,by+16-amount,bw,amount,signal);
		}
	}
	x+=cw+gutter;fill(cr,x,9,1,32,shell.edge);x+=1+gutter;
	text_at(cr,l,x,y,"RAM",9,PANGO_WEIGHT_SEMIBOLD,label);
	if(ram_total>0) g_snprintf(buf,sizeof buf,"%.1f / %.0f GiB",ram_used,ram_total);else g_strlcpy(buf,"—",sizeof buf);
	text_at(cr,l,x,18,buf,10,PANGO_WEIGHT_SEMIBOLD,value);
	fill(cr,x,35,rw,4,shell.header);
	if(ram_total>0) fill(cr,x,35,rw*ram_used/ram_total,4,signal);
	x+=rw+gutter;fill(cr,x,9,1,32,shell.edge);x+=1+gutter;
	text_at(cr,l,x,y,"NET",9,PANGO_WEIGHT_SEMIBOLD,label);
	if(network_known) {
		double peak=.1;
		for(int i=0;i<nnet;i++) peak=MAX(peak,MAX(rx_history[i],tx_history[i]));
		history(cr,rx_history,nnet,x,19,nw,7,peak,signal);
		history(cr,tx_history,nnet,x,19,nw,7,peak,shell_mix(shell.accent,shell.edge,.6));
		g_snprintf(buf,sizeof buf,"↓%.1f  ↑%.1f Mb/s",down,up);
	} else g_strlcpy(buf,"—",sizeof buf);
	text_at(cr,l,x,29,buf,9,PANGO_WEIGHT_MEDIUM,value);
	x+=nw+gutter;fill(cr,x,9,1,32,shell.edge);x+=1+gutter;
	if(c.pwr) {
		paint_power(cr,l,x,y,label,value,signal);
		x+=POWER_COLUMN+gutter;fill(cr,x,9,1,32,shell.edge);x+=1+gutter;
	}
	if(c.ime) {
		ime_keycap(cr,l,x,IME_KEY_TOP);
		x+=IME_KEY_WIDTH+gutter;fill(cr,x,9,1,32,shell.edge);x+=1+gutter;
	}
	double mid=(x+right)/2;
	text_center(cr,l,mid,7,clock_label,14,PANGO_WEIGHT_BOLD,value);
	text_center(cr,l,mid,26,date_label,9,PANGO_WEIGHT_MEDIUM,label);
	g_object_unref(l);
}
// The privacy lamp: a steady filled amber lamp with no idle motion.
static void status_lamp(cairo_t *cr,double x,double y) {
	cairo_pattern_t *glow=cairo_pattern_create_radial(x,y,0,x,y,7);
	shell_stop(glow,0,shell.accent,.5);
	shell_stop(glow,1,shell.accent,0);
	cairo_arc(cr,x,y,7,0,2*G_PI);cairo_set_source(cr,glow);cairo_fill(cr);
	cairo_pattern_destroy(glow);
	cairo_arc(cr,x,y,3,0,2*G_PI);ink(cr,shell.accent);cairo_fill(cr);
}
static void text_fit(cairo_t *cr,PangoLayout *l,double x,double y,const char *s,
		int size,PangoWeight weight,unsigned color,double max) {
	if(max<8) return;
	pango_layout_set_width(l,(int)(max*PANGO_SCALE));
	pango_layout_set_ellipsize(l,PANGO_ELLIPSIZE_END);
	text_at(cr,l,x,y,s,size,weight,color);
	pango_layout_set_width(l,-1);
	pango_layout_set_ellipsize(l,PANGO_ELLIPSIZE_NONE);
}
// Display px from the left inner edge; a full slot carries the kind and app
// as text, a compact one only the lamps. The divider closes the column.
static void paint_status(GtkDrawingArea *a,cairo_t *cr,int w,int h,gpointer user) {
	(void)a;(void)h;(void)user;
	const int span=w-HOME_DISPLAY_INSET;
	if(!status_count || span<20) return;
	cairo_translate(cr,HOME_DISPLAY_INSET,HOME_DISPLAY_TOP);
	const double lamp_y[2][2]={{12,0},{13,32}};
	const double *ly=lamp_y[status_count>1];
	if(span>=60) {
		PangoLayout *l=pango_cairo_create_layout(cr);
		if(status_count==1) {
			text_at(cr,l,18,7,status_label[0],9,PANGO_WEIGHT_BOLD,shell.accent);
			text_fit(cr,l,6,23,status_app[0],11,PANGO_WEIGHT_SEMIBOLD,shell.text,STATUS_SLOT_WIDTH);
		} else for(int i=0;i<2;i++) {
			double y=8+19*i;
			text_at(cr,l,18,y,status_label[i],9,PANGO_WEIGHT_BOLD,shell.accent);
			int lw=0;pango_layout_get_pixel_size(l,&lw,NULL);
			text_fit(cr,l,22+lw,y,status_app[i],9,PANGO_WEIGHT_SEMIBOLD,shell.text,STATUS_SLOT_WIDTH-16-lw);
		}
		g_object_unref(l);
	}
	for(int i=0;i<status_count;i++) status_lamp(cr,10,ly[i]);
	fill(cr,span-10,9,1,32,shell.edge);
	if(status_ring>=0 && status_ring<1) {
		// One ring when an app starts capturing; it stays inside the glass.
		cairo_arc(cr,10,ly[0],4+9*status_ring,0,2*G_PI);
		shell_ink(cr,shell.accent,.85*(1-status_ring));
		cairo_set_line_width(cr,1.4);cairo_stroke(cr);
	}
}
void home_slash_face(GtkDrawingArea *a,cairo_t *cr,int w,int h,gpointer unused) {
	(void)a;(void)unused;
	box(cr,0,0,w,h,10,shell.glass,shell_mix(shell.edge,shell.glass,.25),shell_mix(shell.edge,shell.glass,.65));
}
static gboolean notice_open;
static int notice_unread,systems_center;
static gboolean systems_open,systems_out_muted,systems_mic_muted;


// Match the approved 24-unit icon references at dock size.
void home_apps_glyph(cairo_t *cr) {
	for(int x=3;x<=17;x+=7) for(double y=6.5;y<=13.5;y+=7) {
		const double r=.55;
		cairo_new_sub_path(cr);
		cairo_arc(cr,x+4-r,y+r,r,-G_PI_2,0);
		cairo_arc(cr,x+4-r,y+4-r,r,0,G_PI_2);
		cairo_arc(cr,x+r,y+4-r,r,G_PI_2,G_PI);
		cairo_arc(cr,x+r,y+r,r,G_PI,3*G_PI_2);
		cairo_close_path(cr);
	}
}

struct button_travel {
	double lift,from,to;
	gint64 start;
	guint tick;
};

enum { KEY_PRESS_MS=60, KEY_RELEASE_MS=105 };

static void button_refresh(GtkWidget *button) {
	GtkWidget *child=gtk_button_get_child(GTK_BUTTON(button));
	if(GTK_IS_OVERLAY(child)) child=gtk_overlay_get_child(GTK_OVERLAY(child));
	if(child) gtk_widget_queue_draw(child);
}

static gboolean advance_button_travel(GtkWidget *button,GdkFrameClock *clock,gpointer data) {
	struct button_travel *travel=data;
	const int duration=travel->to?KEY_PRESS_MS:KEY_RELEASE_MS;
	gboolean animations;
	g_object_get(gtk_widget_get_settings(button),"gtk-enable-animations",&animations,NULL);
	double elapsed=(gdk_frame_clock_get_frame_time(clock)-travel->start)/1000.;
	double t=animations?CLAMP(elapsed/duration,0.,1.):1;
	double u=1-pow(1-t,3);
	travel->lift=mix(travel->from,travel->to,u);
	button_refresh(button);
	if(t<1) return G_SOURCE_CONTINUE;
	travel->tick=0;
	return G_SOURCE_REMOVE;
}

static double button_depression(GtkWidget *button) {
	struct button_travel *travel=g_object_get_data(G_OBJECT(button),"mht-button-travel");
	return travel?travel->lift:0;
}

static void button_travel_reset(GtkWidget *button,gpointer unused) {
	(void)unused;
	struct button_travel *travel=g_object_get_data(G_OBJECT(button),"mht-button-travel");
	if(!travel) return;
	if(travel->tick) gtk_widget_remove_tick_callback(button,travel->tick);
	*travel=(struct button_travel){0};
}

static void update_button_travel(GtkWidget *button) {
	struct button_travel *travel=g_object_get_data(G_OBJECT(button),"mht-button-travel");
	if(!travel) {
		travel=g_new0(struct button_travel,1);
		g_object_set_data_full(G_OBJECT(button),"mht-button-travel",travel,g_free);
		g_signal_connect(button,"unmap",G_CALLBACK(button_travel_reset),NULL);
	}
	double to=gtk_widget_is_sensitive(button) &&
		(gtk_widget_get_state_flags(button)&GTK_STATE_FLAG_ACTIVE)?1:0;
	if(travel->to==to) return;
	gboolean animations=TRUE;
	g_object_get(gtk_widget_get_settings(button),"gtk-enable-animations",&animations,NULL);
	if(travel->tick) {
		gtk_widget_remove_tick_callback(button,travel->tick);
		travel->tick=0;
	}
	travel->to=to;
	if (!animations || !gtk_widget_get_mapped(button)) {
		travel->lift=to;
		return;
	}
	// Make even a sub-frame tap visible without delaying the action.
	travel->from=travel->lift=to?MAX(.32,travel->lift):travel->lift;
	travel->start=g_get_monotonic_time();
	travel->tick=gtk_widget_add_tick_callback(button,advance_button_travel,travel,NULL);
}

// One machined face, independent of the glyph/text and the widget hit box.
static void mechanical_face(cairo_t *cr,int w,int h,GtkWidget *button,
		gboolean toggled,gboolean primary) {
	if(w<5 || h<5) return;
	GtkStateFlags state=gtk_widget_get_state_flags(button);
	gboolean safe=gtk_widget_is_sensitive(button);
	double travel=safe?button_depression(button):0;
	gboolean hover=safe && (state&GTK_STATE_FLAG_PRELIGHT);
	gboolean bright=safe && (toggled || primary);
	double cut=MIN(5,(MIN(w,h)-2)*.5);
	if(shell.machined) {
		// A raised cap in a fixed box: only the cap and its lip move.
		unsigned key=(safe?0:SHELL_KEY_OFF)|(hover?SHELL_KEY_HOVER:0)|
			(toggled?SHELL_KEY_ON:0)|(primary?SHELL_KEY_PRIMARY:0);
		if(safe && gtk_widget_has_visible_focus(button) && MIN(w,h)>14) key|=SHELL_KEY_FOCUS;
		shell_key_with_travel(cr,0,0,w,h,MIN(cut,h>32?5.:3.5),key,travel);
		return;
	}
	struct point p[]={{cut,0},{w-cut,0},{w,cut},{w,h-cut},{w-cut,h},{cut,h},{0,h-cut},{0,cut}};
	contour(cr,p,G_N_ELEMENTS(p),.6);
	cairo_save(cr);
	cairo_clip_preserve(cr);
	unsigned raised=bright?shell.active_header:hover?shell.header:shell.metal;
	unsigned sunk=shell.well;
	ink(cr,safe?mix_ink(raised,sunk,travel):shell.metal);
	cairo_paint(cr);
	if (safe) {
		double lip=1-travel;
		shell_ink(cr,shell.well,.72*lip);
		cairo_rectangle(cr,0,h-3,w,3);cairo_fill(cr);
		ink(cr,mix_ink(hover||bright?shell.member_edge:shell.edge,sunk,travel));
		cairo_rectangle(cr,cut,.92,w-2*cut,1);cairo_fill(cr);
		// As the raised lip recedes, a narrow inner shadow makes the
		// depression readable even at fractional output scales.
		shell_ink(cr,shell_mix(shell.well,SHELL_BLACK,.4),.7*travel);
		cairo_rectangle(cr,1,1.9+travel,w-2,2);cairo_fill(cr);
	}
	cairo_restore(cr);
	contour(cr,p,G_N_ELEMENTS(p),.6);
	ink(cr,bright?shell.focus:hover?shell.member_edge:shell.edge);
	cairo_set_line_width(cr,1);cairo_stroke(cr);
	if (safe && gtk_widget_has_visible_focus(button) && MIN(w,h)>14) {
		contour(cr,p,G_N_ELEMENTS(p),3.2);
		ink(cr,shell.focus);
		cairo_set_line_width(cr,.85);cairo_stroke(cr);
	}
}

static void draw_icon(GtkDrawingArea *a,cairo_t *cr,int w,int h,gpointer data) {
	int act=GPOINTER_TO_INT(data);
	GtkWidget *widget=gtk_widget_get_parent(GTK_WIDGET(a));
	GtkStateFlags state=gtk_widget_get_state_flags(widget);
	gboolean selected=(act==HOME_NOTIFICATIONS&&notice_open)||(act==HOME_AUDIO&&systems_open);
	gboolean safe=gtk_widget_is_sensitive(widget);
	gboolean active=selected || (state & (GTK_STATE_FLAG_PRELIGHT|GTK_STATE_FLAG_ACTIVE));
	mechanical_face(cr,w,h,widget,selected,FALSE);
	cairo_save(cr);
	const double depression=safe?button_depression(widget):0;
	// The machined cap is shorter than its box by the lower lip.
	cairo_translate(cr,w*.5,h*.5+(shell.machined? -1.5+1.5*(selected?1:depression):depression));
	if(w<30) {double scale=CLAMP((w-3)/17.,.1,.85);cairo_scale(cr,scale,scale);}
	if(shell.machined) ink(cr,!safe?shell_mix(shell.metal,SHELL_BLACK,.32):selected?shell.accent:shell.metal_ink);
	else ink(cr,!safe?shell_mix(shell.edge,shell.glass,.2):active?shell.active_ink:shell.metal_ink);
	cairo_set_line_width(cr,1.25);cairo_set_line_cap(cr,CAIRO_LINE_CAP_ROUND);cairo_set_line_join(cr,CAIRO_LINE_JOIN_ROUND);
	switch(act) {
	case HOME_RELOAD:
		cairo_arc(cr,0,0,6,-2.70,-.24);cairo_new_sub_path(cr);
		cairo_arc(cr,0,0,6,.44,2.9);
		cairo_new_sub_path(cr);cairo_move_to(cr,3,-1);cairo_line_to(cr,6,-1);cairo_line_to(cr,7,-4);
		cairo_new_sub_path(cr);cairo_move_to(cr,-3,1);cairo_line_to(cr,-6,1);cairo_line_to(cr,-7,4);break;
	case HOME_AUDIO:
		// Systems: three control tracks with their knobs at different levels.
		for(int k=0;k<3;k++) {
			double x=-5+5*k,knob=(double[]){2,-3,4}[k];
			path(cr,x,-7,x,knob-1.6);path(cr,x,knob+1.6,x,7);
			cairo_rectangle(cr,x-2,knob-1.6,4,3.2);
		}
		break;
	case HOME_NOTIFICATIONS:
		cairo_move_to(cr,-7,4);cairo_curve_to(cr,-4,2,-5,-1,-4,-4);
		cairo_curve_to(cr,-3,-8,3,-8,4,-4);cairo_curve_to(cr,5,-1,4,2,7,4);
		cairo_close_path(cr);cairo_new_sub_path(cr);cairo_arc(cr,0,4,2,0,G_PI);break;
	case HOME_LOCK:
		cairo_rectangle(cr,-7,-1,14,9);
		cairo_new_sub_path(cr);cairo_move_to(cr,-4,-1);cairo_line_to(cr,-4,-4);
		cairo_arc(cr,0,-4,4,G_PI,2*G_PI);cairo_line_to(cr,4,-1);path(cr,0,3,0,5);break;
	default: break;
	}
	cairo_stroke(cr);
	if(act==HOME_AUDIO && (systems_out_muted || systems_mic_muted)) {
		// Small struck marks: speaker bottom-right, microphone bottom-left.
		cairo_set_line_width(cr,1);
		if(systems_out_muted) {
			cairo_move_to(cr,10,4);cairo_line_to(cr,11.5,4);cairo_line_to(cr,14,2);cairo_line_to(cr,14,9);
			cairo_line_to(cr,11.5,7);cairo_line_to(cr,10,7);cairo_close_path(cr);
			path(cr,9,10,16,1);
		}
		if(systems_mic_muted) {
			cairo_rectangle(cr,-14,1.5,3,5);
			cairo_move_to(cr,-15.5,5.5);cairo_curve_to(cr,-15.5,9,-9.5,9,-9.5,5.5);path(cr,-12.5,8.5,-12.5,10);
			path(cr,-16,10,-9,1);
		}
		cairo_stroke(cr);
	}
	if(act==HOME_NOTIFICATIONS && notice_unread>0) {
		ink(cr,shell.machined?(selected?shell.accent:shell.primary):shell.metal_ink);cairo_arc(cr,9,-9,2.4,0,2*G_PI);cairo_fill(cr);
	}
	cairo_restore(cr);
}

static int wing_width(int faces,struct home_wing_fit fit) {
	return faces>0?2*fit.inset+faces*fit.face+(faces-1)*fit.gap:0;
}

static struct home_wing_fit fit_buttons(int wing,int faces) {
	const struct home_wing_fit normal={HOME_BUTTON_WIDTH,HOME_BUTTON_GAP,HOME_BUTTON_INSET};
	if(faces<1 || wing>=wing_width(faces,normal)) return normal;
	// Narrow outputs only: compact faces and gaps equally so every action stays reachable.
	struct home_wing_fit fit={0,wing>=150?8:wing>=100?5:wing>=66?3:1,wing>=150?13:wing>=100?9:wing>=66?6:3};
	fit.face=MAX(4,MIN(HOME_BUTTON_WIDTH,(wing-2*fit.inset-(faces-1)*fit.gap)/faces));
	return fit;
}

static int count_slots(GtkWidget *const slots[3]) {
	int count=0;
	for(int i=0;i<3;i++) if(slots[i]) count++;
	return count;
}

struct home_dock_geometry home_dock_measure(int output_width,gboolean node,gboolean node_telemetry) {
	const int left_faces=node?count_slots(node_left):1;
	const int right_faces=node?count_slots(node_right):HOME_NOTIFICATIONS-HOME_AUDIO+1;
	const int max_faces=MAX(left_faces,right_faces);
	const int preview_min=2*HOME_DISPLAY_INSET+NODE_PREVIEW_MIN_WIDTH;
	const int full_readout=NODE_TELEMETRY_GAP+NODE_TELEMETRY_FULL_WIDTH;
	const int preferred_readout=NODE_TELEMETRY_GAP+NODE_TELEMETRY_PREFERRED_WIDTH;
	const int available=MAX(1,output_width-24);
	const int compact_tray=node?preview_min:48;
	const int wing_budget=MAX(0,(available-compact_tray)/2);
	const struct home_wing_fit fit=fit_buttons(wing_budget,max_faces);
	const int left=wing_width(left_faces,fit),right=wing_width(right_faces,fit);
	// Keep the bay centered, so the fuller wing limits the available span.
	const int tray_limit=MAX(1,available-2*MAX(left,right));
	const int normal_wing=wing_width(max_faces,(struct home_wing_fit){HOME_BUTTON_WIDTH,HOME_BUTTON_GAP,HOME_BUTTON_INSET});
	const int viewport_bay=(int)lround(output_width*.70)-2*normal_wing;
	// Grow the bay for the readout without using the existing preview room.
	const int wanted=node?MAX(viewport_bay,preview_min+full_readout)+preferred_readout-full_readout:492;
	const int base=MIN(tray_limit,wanted);
	const int spare=tray_limit-base;
	const int room=base-2*HOME_DISPLAY_INSET;
	const int min_node_readout=NODE_TELEMETRY_GAP+NODE_TELEMETRY_MIN_WIDTH;
	const int readout_room=room-NODE_PREVIEW_MIN_WIDTH;
	const int node_reserve=NODE_PREVIEW_MIN_WIDTH+
		(node_telemetry && readout_room>=min_node_readout?MIN(readout_room,preferred_readout):0);
	const int reserve=node?node_reserve:MIN(145,MAX(32,room-40));
	const int media=media_player_width(node,output_width,spare,MAX(0,room-reserve));
	const int tray=base+MIN(spare,media);
	const int x=MAX(0,(output_width-tray)/2-left);
	return (struct home_dock_geometry){x,left+tray+right,left,tray,media,fit};
}

static void place(GtkWidget *child,int x,int y,int w,int h) {
	gtk_widget_set_size_request(child,MAX(0,w),MAX(0,h));
	gtk_fixed_move(GTK_FIXED(dock),child,x,y);
}
static void activate(GtkButton *b,gpointer d) {(void)b;on_action(GPOINTER_TO_INT(d));}
static void readout_clicked(GtkButton *b,gpointer d) {(void)b;if(on_readout) on_readout(GPOINTER_TO_INT(d));}
static void status_clicked(GtkButton *b,gpointer d) {(void)b;(void)d;if(on_status) on_status();}
static void ime_clicked(GtkButton *b,gpointer d) {(void)b;(void)d;fcitx_bus_switch();}
static void button_state(GtkWidget *w,GtkStateFlags previous,gpointer d) {
	(void)previous;(void)d;button_refresh(w);
}
static void mechanical_button_state(GtkWidget *w,GtkStateFlags previous,gpointer d) {
	(void)previous;(void)d;
	update_button_travel(w);
	button_refresh(w);
}

static void draw_settings_button(GtkDrawingArea *a,cairo_t *cr,int w,int h,gpointer data) {
	GtkWidget *button=gtk_widget_get_parent(gtk_widget_get_parent(GTK_WIDGET(a)));
	gboolean toggled=GTK_IS_TOGGLE_BUTTON(button) &&
		gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(button));
	mechanical_face(cr,w,h,button,toggled,GPOINTER_TO_INT(data));
}

void home_mechanical_button(GtkWidget *button,gboolean primary) {
	// Wrap existing content without replacing its label, mnemonic or glyph.
	GtkWidget *label=gtk_button_get_child(GTK_BUTTON(button));
	if(GTK_IS_LABEL(label))
		gtk_accessible_update_property(GTK_ACCESSIBLE(button),GTK_ACCESSIBLE_PROPERTY_LABEL,
			gtk_label_get_text(GTK_LABEL(label)),-1);
	g_object_ref(label);
	gtk_button_set_child(GTK_BUTTON(button),NULL);
	GtkWidget *surface=gtk_overlay_new(),*face=gtk_drawing_area_new();
	gtk_widget_set_can_target(face,FALSE);
	gtk_widget_set_can_target(label,FALSE);
	gtk_widget_add_css_class(button,"home-mechanical-button");
	gtk_widget_add_css_class(label,"home-mechanical-label");
	if(primary) gtk_widget_add_css_class(button,"home-mechanical-primary");
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(face),draw_settings_button,GINT_TO_POINTER(primary),NULL);
	gtk_overlay_set_child(GTK_OVERLAY(surface),face);
	gtk_overlay_add_overlay(GTK_OVERLAY(surface),label);
	gtk_overlay_set_measure_overlay(GTK_OVERLAY(surface),label,TRUE);
	gtk_button_set_child(GTK_BUTTON(button),surface);
	g_signal_connect(button,"state-flags-changed",G_CALLBACK(mechanical_button_state),NULL);
	g_object_unref(label);
}

static void paint_node_telemetry(GtkDrawingArea *,cairo_t *,int,int,gpointer);
// While only a Node rail's width changes, the dock stands in for the Node
// telemetry layer, so it uses that layer's layout at that layer's height.
static void paint_dock_telemetry(GtkDrawingArea *a,cairo_t *cr,int w,int h,gpointer user) {
	if(!home_dock_node_lane(NULL,NULL,NULL)) {paint_telemetry(a,cr,w,h,user);return;}
	cairo_translate(cr,0,NODE_TELEMETRY_LAYER_TOP-HOME_DISPLAY_TOP);
	paint_node_telemetry(a,cr,w,h,user);
}

GtkWidget *home_dock_new(void (*action)(enum home_action)) {
	on_action=action;
	dock=gtk_fixed_new();
	gtk_widget_set_direction(dock,GTK_TEXT_DIR_LTR);
	gtk_widget_set_halign(dock,GTK_ALIGN_START);
	gtk_widget_set_valign(dock,GTK_ALIGN_END);
	gap_target=drawn_gap=panel_gap();
	gap_now=gap_target;
	gtk_widget_set_margin_bottom(dock,drawn_gap);
	rail=gtk_drawing_area_new();telemetry=gtk_drawing_area_new();
	GtkWidget *areas[]={rail,telemetry};
	GtkDrawingAreaDrawFunc draw[]={paint_rail,paint_dock_telemetry};
	for(size_t i=0;i<G_N_ELEMENTS(areas);i++){
		gtk_widget_set_can_target(areas[i],FALSE);
		gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(areas[i]),draw[i],NULL,NULL);
		gtk_fixed_put(GTK_FIXED(dock),areas[i],0,0);
	}
	// Openers rest bare between the bay and the readings; Tab reaches them
	// left to right before the dock buttons.
	const char *readout_names[]={"CPU and memory history","Network: open Wi-Fi","Battery: open Power","Calendar"};
	for(int r=0;r<HOME_READOUTS;r++) {
		GtkWidget *b=gtk_button_new();
		gtk_button_set_child(GTK_BUTTON(b),gtk_box_new(GTK_ORIENTATION_HORIZONTAL,0));
		analog_button_style(b,0,0);
		analog_button_bare(b);
		gtk_widget_set_focus_on_click(b,FALSE);
		gtk_accessible_update_property(GTK_ACCESSIBLE(b),GTK_ACCESSIBLE_PROPERTY_LABEL,readout_names[r],-1);
		gtk_accessible_update_state(GTK_ACCESSIBLE(b),GTK_ACCESSIBLE_STATE_EXPANDED,FALSE,-1);
		g_signal_connect(b,"clicked",G_CALLBACK(readout_clicked),GINT_TO_POINTER(r));
		gtk_fixed_put(GTK_FIXED(dock),b,0,0);
		gtk_widget_insert_after(b,dock,r?readout_openers[r-1]:rail);
		gtk_widget_set_visible(b,FALSE);
		readout_openers[r]=b;
	}
	ime_opener=gtk_button_new();
	gtk_button_set_child(GTK_BUTTON(ime_opener),gtk_box_new(GTK_ORIENTATION_HORIZONTAL,0));
	analog_button_style(ime_opener,0,0);
	analog_button_bare(ime_opener);
	gtk_widget_set_focus_on_click(ime_opener,FALSE);
	g_signal_connect(ime_opener,"clicked",G_CALLBACK(ime_clicked),NULL);
	gtk_fixed_put(GTK_FIXED(dock),ime_opener,0,0);
	gtk_widget_insert_after(ime_opener,dock,readout_openers[HOME_READOUT_POWER]);
	gtk_widget_set_visible(ime_opener,FALSE);
	// The Status opener rests under its paint, left of the readouts in Tab order.
	status_opener=gtk_button_new();
	gtk_button_set_child(GTK_BUTTON(status_opener),gtk_box_new(GTK_ORIENTATION_HORIZONTAL,0));
	analog_button_style(status_opener,0,0);
	analog_button_bare(status_opener);
	gtk_widget_set_focus_on_click(status_opener,FALSE);
	gtk_accessible_update_state(GTK_ACCESSIBLE(status_opener),GTK_ACCESSIBLE_STATE_EXPANDED,FALSE,-1);
	g_signal_connect(status_opener,"clicked",G_CALLBACK(status_clicked),NULL);
	gtk_fixed_put(GTK_FIXED(dock),status_opener,0,0);
	gtk_widget_insert_after(status_opener,dock,rail);
	gtk_widget_set_visible(status_opener,FALSE);
	status_paint=gtk_drawing_area_new();
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(status_paint),paint_status,NULL,NULL);
	gtk_widget_set_can_target(status_paint,FALSE);
	gtk_fixed_put(GTK_FIXED(dock),status_paint,0,0);
	gtk_widget_set_visible(status_paint,FALSE);
	health_lamp=gtk_drawing_area_new();
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(health_lamp),paint_health,NULL,NULL);
	gtk_widget_set_can_target(health_lamp,FALSE);
	gtk_accessible_update_property(GTK_ACCESSIBLE(health_lamp),GTK_ACCESSIBLE_PROPERTY_LABEL,"System health",
		GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,"CPU/RAM load: no data",-1);
	g_signal_connect(health_lamp,"map",G_CALLBACK(update_health_tick),NULL);
	g_signal_connect(health_lamp,"unmap",G_CALLBACK(update_health_tick),NULL);
	gtk_fixed_put(GTK_FIXED(dock),health_lamp,0,0);
	gtk_widget_set_visible(health_lamp,FALSE);
	const char *labels[]={"Reload configuration (Home only)",
		"Systems","Lock host session","Notices"};
	for(int i=0;i<HOME_ACTIONS;i++){
		GtkWidget *ink_widget=gtk_drawing_area_new();
		gtk_widget_set_can_target(ink_widget,FALSE);
		gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(ink_widget),draw_icon,GINT_TO_POINTER(i),NULL);
		buttons[i]=gtk_button_new();
		gtk_widget_add_css_class(buttons[i],"home-dock-button");
		gtk_widget_set_focus_on_click(buttons[i],FALSE);
		gtk_accessible_update_property(GTK_ACCESSIBLE(buttons[i]),GTK_ACCESSIBLE_PROPERTY_LABEL,labels[i],-1);
		gtk_button_set_child(GTK_BUTTON(buttons[i]),ink_widget);
		g_signal_connect(buttons[i],"clicked",G_CALLBACK(activate),GINT_TO_POINTER(i));
		g_signal_connect(buttons[i],"state-flags-changed",G_CALLBACK(mechanical_button_state),NULL);
		gtk_fixed_put(GTK_FIXED(dock),buttons[i],0,0);
	}
	return dock;
}

static double ease(double x) {return x<.5?2*x*x:1-pow(-2*x+2,2)/2;}
static double unit(double x) {return CLAMP(x,0.,1.);}
static struct dock_shape mix_shape(const struct dock_shape *a,const struct dock_shape *b,double x) {
	return (struct dock_shape){mix(a->w,b->w,x),mix(a->wing,b->wing,x),mix(a->tray,b->tray,x),
		mix(a->face,b->face,x),mix(a->gap,b->gap,x),mix(a->inset,b->inset,x),
		mix(a->tel_x,b->tel_x,x),mix(a->tel_w,b->tel_w,x),mix(a->tel_a,b->tel_a,x),
		mix(a->status,b->status,x),mix(a->rise,b->rise,x),
		mix(a->lane_x,b->lane_x,x),mix(a->lane_w,b->lane_w,x)};
}
static gboolean shape_equal(const struct dock_shape *a,const struct dock_shape *b) {
	return memcmp(a,b,sizeof *a)==0;
}
static gboolean motion_allowed(void) {
	gboolean allowed=TRUE;
	g_object_get(gtk_widget_get_settings(dock),"gtk-enable-animations",&allowed,NULL);
	return allowed && gtk_widget_get_mapped(dock);
}
static gboolean settled(void) {return mode_pos==mode_target && shape_k>=1;}
static gboolean still(void) {return settled() && gap_k>=1;}
gboolean home_dock_node_settled(void) {
	return node_shown && settled() && mode_target==1 && gtk_widget_get_visible(dock);
}

gboolean home_dock_node_lane(int *left,int *x,int *width) {
	if(left) *left=drawn_x;
	if(x) *x=(int)lround(drawn.lane_x);
	if(width) *width=(int)lround(drawn.lane_w);
	return node_shown && mode_target==1 && mode_pos==1 && gtk_widget_get_visible(dock);
}

gboolean home_dock_home_settled(void) { return mode_target==0 && mode_pos==mode_target; }

// Slots hang from the outer wing edges, so faces ride the moving rim.
// A changing face sinks into the rail and its replacement rises (8 px).
static void place_slot(GtkWidget *b,int side,int slot,double alpha,double sink,const struct dock_shape *s) {
	if(!b) return;
	int face=(int)lround(s->face),gap=(int)lround(s->gap),inset=(int)lround(s->inset);
	int offset=inset+slot*(face+gap);
	int x=side<0?offset:drawn_w-offset-face;
	int wing=side<0?drawn_wing:drawn_w-drawn_wing-drawn_tray;
	// Keep a changing face inside its wing as the shoulder moves past it.
	alpha*=unit((wing-offset-face)/(double)MAX(1,inset));
	gboolean live=alpha>.001;
	gtk_widget_set_visible(b,live);
	if(!live) return;
	gtk_widget_set_opacity(b,alpha);
	gtk_widget_set_can_target(b,alpha>=.999);
	place(b,x,drawn_rise+18+(int)lround(8*sink),face,HOME_BUTTON_HEIGHT);
}
int home_dock_rise(void) {return drawn_rise;}
int home_dock_drawn_gap(void) {return drawn_gap;}
int home_dock_display_top(void) {return HOME_DISPLAY_TOP+drawn_rise;}
static void apply_shape(void) {
	if(!dock) return;
	double e=ease(mode_pos);
	struct dock_shape target_node=node_ready?node_shape:home_shape;
	if(target_node.tel_a<=0) {
		// Telemetry without a Node readout fades in place instead of moving.
		target_node.tel_x=target_node.wing+(target_node.tray-home_shape.tel_w)/2;
		target_node.tel_w=home_shape.tel_w;
	}
	struct dock_shape base=mix_shape(&home_shape,&target_node,e);
	base.tel_a=mix(home_shape.tel_a,target_node.tel_a,unit(2*e));
	drawn=shape_k<1?mix_shape(&shape_from,&base,ease(shape_k)):base;
	int w=MAX(1,(int)lround(drawn.w));
	int old_x=drawn_x,old_width=drawn_w,old_bell=drawn_bell_center,old_rise=drawn_rise,old_gap=drawn_gap;
	gap_now=gap_k<1?mix(gap_from,gap_target,ease(gap_k)):gap_target;
	drawn_gap=(int)lround(gap_now);
	gtk_widget_set_margin_bottom(dock,drawn_gap);
	drawn_w=w;
	drawn_wing=(int)lround(drawn.wing);
	drawn_tray=(int)lround(drawn.tray);
	drawn_rise=(int)lround(drawn.rise);
	const int display_top=home_dock_display_top();
	drawn_x=MAX(0,(output-drawn_tray)/2-drawn_wing);
	drawn_bell_center=drawn_x+w-(int)lround(drawn.inset)-(int)lround(drawn.face)/2;
	gtk_widget_set_margin_start(dock,drawn_x);
	place(rail,0,drawn_rise,w,HOME_HEIGHT);
	gtk_widget_queue_draw(rail);

	// A settled Node shows telemetry on its own small paint-only layer.
	int tel_x=(int)lround(drawn.tel_x),tel_w=(int)lround(drawn.tel_w);
	if(mode_target==0) {
		const int media=home_shown && settled()?home_media:0;
		media_player_place(drawn_wing+drawn_tray-HOME_DISPLAY_INSET-media,media);
	} else if(!settled())media_player_place(0,0);
	gboolean tel=tel_w>=32 && drawn.tel_a>.01 && !home_dock_node_settled();
	place(telemetry,tel_x,display_top,tel_w,NODE_TELEMETRY_SCREEN_HEIGHT);
	gtk_widget_set_opacity(telemetry,unit(drawn.tel_a));
	gtk_widget_set_visible(telemetry,tel);
	gtk_widget_queue_draw(telemetry);
	place(health_lamp,tel_x+10,display_top+12,HEALTH_LAMP_SIZE,HEALTH_LAMP_SIZE);
	gtk_widget_set_opacity(health_lamp,unit(drawn.tel_a));
	gtk_widget_set_visible(health_lamp,tel && tel_w>=HEALTH_MIN_WIDTH && !home_dock_node_lane(NULL,NULL,NULL));
	// The Status slot holds the left of the display in both modes; only
	// settled Home adds its opener. A Node's slot takes no input or focus.
	int status_w=(int)lround(drawn.status);
	gboolean status=status_count>0 && status_w>=20;
	gboolean status_home=status && home_shown && mode_target==0 && mode_pos==0;
	gtk_widget_set_visible(status_paint,status);
	if(status) {
		place(status_paint,drawn_wing,drawn_rise,HOME_DISPLAY_INSET+status_w,HOME_HEIGHT);
		gtk_widget_queue_draw(status_paint);
	}
	gtk_widget_set_visible(status_opener,status_home);
	if(status_home) place(status_opener,drawn_wing+HOME_DISPLAY_INSET+2,display_top+2,
		status_w>=60?STATUS_SLOT_WIDTH+8:status_w-6,43);
	gtk_accessible_update_state(GTK_ACCESSIBLE(status_paint),GTK_ACCESSIBLE_STATE_HIDDEN,status_home,-1);
	// Readout openers exist only on settled Home; a Node readout is paint-only.
	gboolean readouts=tel && home_shown && mode_target==0 && mode_pos==0;
	for(int r=0;r<HOME_READOUTS;r++) {
		int x=0,y=0,tw=0,th=0;
		gboolean live=readouts && readout_target(tel_w,r,&x,&y,&tw,&th);
		gtk_widget_set_visible(readout_openers[r],live);
		if(live) place(readout_openers[r],tel_x+x,display_top+y,tw,th);
		readout_center[r]=live?drawn_x+tel_x+x+tw/2:-1;
	}
	// Node telemetry paints on its own layer at the same offsets; its
	// keycap opener stays on this surface, under that paint.
	gboolean node_readout_full=home_dock_node_settled() && drawn.tel_a>.5 && tel_w>=NODE_TELEMETRY_FULL_WIDTH;
	const struct telemetry_columns ime_c=telemetry_columns(tel_w);
	gboolean ime_live=*ime_label && ime_c.ime>0 && tel_w>=304 && (readouts || node_readout_full);
	gtk_widget_set_visible(ime_opener,ime_live);
	if(ime_live) place(ime_opener,tel_x+(int)ime_c.ime-3,display_top+IME_KEY_TOP-3,
		IME_KEY_WIDTH+6,IME_KEY_HEIGHT+6);

	double out=unit(2*e),in=unit(2*e-1);
	place_slot(buttons[HOME_RELOAD],-1,0,1-out,out,&drawn);
	for(int i=0;i<3;i++) place_slot(node_left[i],-1,i,in,1-in,&drawn);
	// Both modes keep the bell in the outer right slot; it does not sink.
	place_slot(buttons[HOME_NOTIFICATIONS],1,0,e<.5,0,&drawn);
	place_slot(node_right[0],1,0,e>=.5,0,&drawn);
	place_slot(buttons[HOME_LOCK],1,1,1-out,out,&drawn);
	place_slot(buttons[HOME_AUDIO],1,2,1-out,out,&drawn);
	for(int i=1;i<3;i++) place_slot(node_right[i],1,i,in,1-in,&drawn);
	// The preview lane rides every step of a changing rail.
	const gboolean rides=shape_k<1 && home_dock_node_lane(NULL,NULL,NULL);
	if((rides || drawn_x!=old_x || w!=old_width || drawn_rise!=old_rise || drawn_bell_center!=old_bell ||
			drawn_gap!=old_gap) && on_resize_cb)
		on_resize_cb();
}
static gboolean morph_step(GtkWidget *widget,GdkFrameClock *clock,gpointer data) {
	(void)widget;(void)data;
	gint64 now=gdk_frame_clock_get_frame_time(clock);
	const gboolean changing=!settled();
	if(!motion_allowed()) {mode_pos=mode_target;shape_k=1;gap_k=1;}
	if(mode_pos!=mode_target) {
		if(!mode_last) mode_last=now;
		double step=(now-mode_last)/(double)HOME_DOCK_MORPH_US;
		mode_last=now;
		mode_pos=mode_target>mode_pos?MIN(mode_target,mode_pos+step):MAX(mode_target,mode_pos-step);
	}
	if(shape_k<1) {
		if(!shape_start) shape_start=now;
		shape_k=MIN(1.,(now-shape_start)/(double)HOME_DOCK_MORPH_US);
	}
	if(gap_k<1) {
		if(!gap_start) gap_start=now;
		gap_k=MIN(1.,(now-gap_start)/(double)HOME_DOCK_MORPH_US);
	}
	apply_shape();
	if(!still()) {
		// The shape can settle first; its lane and readouts do not wait.
		if(changing && settled() && on_settled) on_settled();
		return G_SOURCE_CONTINUE;
	}
	morph_tick=0;
	if(on_settled) on_settled();
	return G_SOURCE_REMOVE;
}
static void morph_stop(void) {
	if(morph_tick) gtk_widget_remove_tick_callback(dock,morph_tick);
	morph_tick=0;
}
static guint settle_idle;
static gboolean settle_later(gpointer data) {
	(void)data;
	settle_idle=0;
	if(on_settled) on_settled();
	return G_SOURCE_REMOVE;
}
static void morph_run(void) {
	if(!gtk_widget_get_visible(dock)) return;
	if(still() || !motion_allowed()) {
		gboolean moved=!still();
		morph_stop();
		mode_pos=mode_target;shape_k=1;gap_k=1;
		apply_shape();
		// Callers are often mid-layout; report the snapped shape afterwards.
		if(moved && !settle_idle) settle_idle=g_idle_add(settle_later,NULL);
		return;
	}
	mode_last=0;
	if(!morph_tick) morph_tick=gtk_widget_add_tick_callback(dock,morph_step,NULL,NULL);
	apply_shape();
}
void home_dock_set_gap(int gap,gboolean node) {
	if(gap_target==gap) return;
	// Home's frame takes a new gap at once, so its dock does too.
	const gboolean glide=gtk_widget_get_visible(dock) && (node || mode_pos>0 || mode_target>0);
	gap_from=gap_now;
	gap_target=gap;
	gap_k=glide?0:1;gap_start=0;
	morph_run();
	if(!gtk_widget_get_visible(dock)) apply_shape();
}
static void retarget(struct dock_shape *target,const struct dock_shape *next,gboolean weighted,gboolean snap) {
	if(shape_equal(target,next)) return;
	if(gtk_widget_get_visible(dock) && weighted && !snap) {
		shape_from=drawn;
		shape_k=0;shape_start=0;
	}
	*target=*next;
	if(snap) shape_k=1;
	morph_run();
	if(!gtk_widget_get_visible(dock)) apply_shape();
}
static void resolve_mode(void) {
	if(!node_shown && !home_shown) {
		// Hold the drawn state; showing another mode later continues from it.
		morph_stop();
		gtk_widget_set_visible(dock,FALSE);
		return;
	}
	double target=node_shown?1:0;
	if(!ever_shown) {mode_pos=target;ever_shown=TRUE;}
	mode_target=target;
	gtk_widget_set_visible(dock,TRUE);
	morph_run();
}
static void set_home_shape(gboolean snap) {
	struct home_dock_geometry g=home_dock_measure(output,FALSE,FALSE);
	home_left=g.x;home_media=g.media;
	const int inner=MAX(0,g.tray-2*HOME_DISPLAY_INSET-g.media);
	const int status=home_dock_status_span(inner,HOME_STATUS_HOME_REST);
	struct dock_shape next={g.width,g.left_wing,g.tray,g.fit.face,g.fit.gap,g.fit.inset,
		g.left_wing+HOME_DISPLAY_INSET+status,inner-status,1,status,0};
	systems_center=g.x+g.width-g.fit.inset-g.fit.face/2-2*(g.fit.face+g.fit.gap);
	retarget(&home_shape,&next,home_shown && !node_shown,snap);
}
void home_dock_media_changed(void) {
	if(output>0)set_home_shape(FALSE);
}
void home_dock_show_home(gboolean shown) {
	if(home_shown==shown && gtk_widget_get_visible(dock)==(home_shown||node_shown)) return;
	home_shown=shown;resolve_mode();
}
void home_dock_show_node(gboolean shown) {
	if(node_shown==shown && gtk_widget_get_visible(dock)==(home_shown||node_shown)) return;
	node_shown=shown;resolve_mode();
}
void home_dock_node_shape(struct home_dock_geometry g,int tel_w,int lane_x,int lane_w,gboolean divider,int status,int rise) {
	struct dock_shape next={g.width,g.left_wing,g.tray,g.fit.face,g.fit.gap,g.fit.inset,
		g.left_wing+HOME_DISPLAY_INSET+status,tel_w,tel_w>0,status,rise,lane_x,lane_w};
	if(node_divider!=divider) {node_divider=divider;gtk_widget_queue_draw(rail);}
	// The Status slot appears or goes at once, with the preview lane.
	gboolean snap=!node_ready || node_output!=output || (int)lround(node_shape.status)!=status;
	node_output=output;
	node_ready=TRUE;
	retarget(&node_shape,&next,mode_pos>0 || mode_target>0,snap);
}
void home_dock_node_buttons(GtkWidget *const left[3],GtkWidget *const right[3]) {
	for(int i=0;i<3;i++) {
		node_left[i]=left[i];node_right[i]=right[i];
		if(left[i]) {gtk_fixed_put(GTK_FIXED(dock),left[i],0,18);gtk_widget_set_visible(left[i],FALSE);}
		if(right[i]) {gtk_fixed_put(GTK_FIXED(dock),right[i],0,18);gtk_widget_set_visible(right[i],FALSE);}
	}
}
void home_dock_morph_handlers(void (*settle)(void),void (*resize)(void)) {
	on_settled=settle;on_resize_cb=resize;
}
GtkWidget *home_dock_widget(void) {return dock;}

void home_dock_layout(int output_width,gboolean reload) {
	gtk_widget_set_sensitive(buttons[HOME_RELOAD],reload);
	// No compositor lock surface exists in the native developer session yet.
	gtk_widget_set_sensitive(buttons[HOME_LOCK],g_strcmp0(g_getenv("MOTHERSHIP_NATIVE_SESSION"),"1")!=0);
	if(output_width==output && home_shape.w>0) return;
	output=output_width;
	mode_pos=mode_target;
	shape_k=1;gap_k=1;
	set_home_shape(TRUE);
	morph_run();
}

int home_dock_left(void) {return home_left;}
int home_dock_width(void) {return (int)home_shape.w;}
int home_dock_notice_center(void) {return drawn_bell_center;}
GtkWidget *home_dock_notice_button(void) {return buttons[HOME_NOTIFICATIONS];}
int home_dock_systems_center(void) {return systems_center;}
GtkWidget *home_dock_systems_button(void) {return buttons[HOME_AUDIO];}
static void systems_redraw(void) {
	if(buttons[HOME_AUDIO]) gtk_widget_queue_draw(gtk_button_get_child(GTK_BUTTON(buttons[HOME_AUDIO])));
}
void home_dock_systems_open(gboolean open) {
	if(systems_open==open) return;
	systems_open=open;
	if(buttons[HOME_AUDIO]) gtk_accessible_update_state(GTK_ACCESSIBLE(buttons[HOME_AUDIO]),GTK_ACCESSIBLE_STATE_EXPANDED,open,-1);
	systems_redraw();
}
void home_dock_systems_mute(gboolean output,gboolean input) {
	if(systems_out_muted==output && systems_mic_muted==input) return;
	systems_out_muted=output;systems_mic_muted=input;
	if(buttons[HOME_AUDIO]) gtk_accessible_update_property(GTK_ACCESSIBLE(buttons[HOME_AUDIO]),GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,
		output && input?"Output and microphone muted":output?"Output muted":input?"Microphone muted":"",-1);
	systems_redraw();
}
void home_dock_notice_open(gboolean open) {
	notice_open=open;
	if(buttons[HOME_NOTIFICATIONS]) gtk_widget_queue_draw(gtk_button_get_child(GTK_BUTTON(buttons[HOME_NOTIFICATIONS])));
}
void home_dock_notice_count(int unread) {
	notice_unread=unread;
	if(buttons[HOME_NOTIFICATIONS]) gtk_widget_queue_draw(gtk_button_get_child(GTK_BUTTON(buttons[HOME_NOTIFICATIONS])));
}
int home_dock_telemetry_width(void) {return (int)home_shape.tel_w;}

void home_dock_readout_handler(void (*activate_readout)(enum home_readout)) {on_readout=activate_readout;}
GtkWidget *home_dock_readout_opener(enum home_readout r) {return r<HOME_READOUTS?readout_openers[r]:NULL;}
int home_dock_readout_center(enum home_readout r) {return r<HOME_READOUTS?readout_center[r]:-1;}
void home_dock_readout_open(enum home_readout r,gboolean open) {
	GtkWidget *b=home_dock_readout_opener(r);
	if(!b) return;
	analog_button_on(b,open);
	gtk_accessible_update_state(GTK_ACCESSIBLE(b),GTK_ACCESSIBLE_STATE_EXPANDED,open,-1);
}
// Each opener's description carries its current reading and changes only
// with a sample.
static void readout_describe(void) {
	static char last[HOME_READOUTS][96];
	char text[HOME_READOUTS][96];
	char cpu_text[16]="—",ram_text[32]="—";
	if(home_cpu>=0) g_snprintf(cpu_text,sizeof cpu_text,"%d%%",home_cpu);
	if(ram_total>0) g_snprintf(ram_text,sizeof ram_text,"%.1f of %.0f GiB",home_ram_used,ram_total);
	g_snprintf(text[HOME_READOUT_LOAD],sizeof text[0],"CPU %s · RAM %s",cpu_text,ram_text);
	if(network_known) g_snprintf(text[HOME_READOUT_NET],sizeof text[0],"Down %.1f · Up %.1f Mb/s",down,up);
	else g_strlcpy(text[HOME_READOUT_NET],"No network data",sizeof text[0]);
	if(power_percent>=0) g_snprintf(text[HOME_READOUT_POWER],sizeof text[0],"%d%%, %s",power_percent,
		power_charge==1?"charging":power_charge==2?"on AC power":power_percent<=20?"reserve power":"on battery");
	else g_strlcpy(text[HOME_READOUT_POWER],"No battery reading",sizeof text[0]);
	if(*day_label) g_snprintf(text[HOME_READOUT_CLOCK],sizeof text[0],"%s, %s",clock_label,day_label);
	else g_strlcpy(text[HOME_READOUT_CLOCK],clock_label,sizeof text[0]);
	for(int r=0;r<HOME_READOUTS;r++) {
		if(!readout_openers[r] || !strcmp(last[r],text[r])) continue;
		g_strlcpy(last[r],text[r],sizeof last[r]);
		gtk_accessible_update_property(GTK_ACCESSIBLE(readout_openers[r]),GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,text[r],-1);
	}
}
void home_dock_readout_day(const char *day) {
	g_strlcpy(day_label,day?day:"",sizeof day_label);
	readout_describe();
}

static void power_redraw(void) {
	if(telemetry && dock && gtk_widget_get_visible(dock)) gtk_widget_queue_draw(telemetry);
}
void home_dock_set_power(gboolean present,int percent,int charge) {
	gboolean layout=present!=power_present;
	if(!layout && percent==power_percent && charge==power_charge) return;
	power_present=present;power_percent=present?CLAMP(percent,0,100):-1;power_charge=charge;
	readout_describe();
	// The column appears or goes: openers and the clock move with it.
	if(layout && output>0) {set_home_shape(TRUE);apply_shape();}
	power_redraw();
}
static gboolean power_ring_step(GtkWidget *w,GdkFrameClock *clock,gpointer data) {
	(void)data;
	gint64 now=gdk_frame_clock_get_frame_time(clock);
	if(!power_ring_start) power_ring_start=now;
	power_ring=(now-power_ring_start)/(double)POWER_RING_US;
	gtk_widget_queue_draw(w);
	if(power_ring<1 && gtk_widget_get_mapped(w)) return G_SOURCE_CONTINUE;
	power_ring=-1;power_ring_tick=0;
	return G_SOURCE_REMOVE;
}
void home_dock_power_ring(void) {
	gboolean allowed=TRUE;
	if(!telemetry) return;
	g_object_get(gtk_widget_get_settings(telemetry),"gtk-enable-animations",&allowed,NULL);
	if(!allowed || !gtk_widget_get_mapped(telemetry) || !power_present) return;
	power_ring_start=0;power_ring=0;
	if(!power_ring_tick) power_ring_tick=gtk_widget_add_tick_callback(telemetry,power_ring_step,NULL,NULL);
}
static gboolean power_flash_end(gpointer unused) {
	(void)unused;
	power_flash_timer=0;power_flash=-1;
	power_redraw();
	return G_SOURCE_REMOVE;
}
void home_dock_power_brightness(int percent) {
	if(!power_present) return;
	power_flash=CLAMP(percent,0,100);
	g_clear_handle_id(&power_flash_timer,g_source_remove);
	power_flash_timer=g_timeout_add(POWER_FLASH_MS,power_flash_end,NULL);
	power_redraw();
}

int home_dock_status_span(int inner,int rest) {
	if(!status_count) return 0;
	if(inner-HOME_STATUS_SPAN>=rest) return HOME_STATUS_SPAN;
	return inner-HOME_STATUS_COMPACT>=MIN(rest,53)?HOME_STATUS_COMPACT:0;
}
void home_dock_status_handlers(void (*activate)(void),void (*changed)(void)) {
	on_status=activate;on_status_changed=changed;
}
GtkWidget *home_dock_status_opener(void) {return status_opener;}
void home_dock_status_open(gboolean open) {
	if(!status_opener) return;
	analog_button_on(status_opener,open);
	gtk_accessible_update_state(GTK_ACCESSIBLE(status_opener),GTK_ACCESSIBLE_STATE_EXPANDED,open,-1);
}
static gboolean status_ring_step(GtkWidget *w,GdkFrameClock *clock,gpointer data) {
	(void)data;
	gint64 now=gdk_frame_clock_get_frame_time(clock);
	if(!status_ring_start) status_ring_start=now;
	status_ring=(now-status_ring_start)/(double)STATUS_RING_US;
	gtk_widget_queue_draw(w);
	if(status_ring<1 && gtk_widget_get_mapped(w)) return G_SOURCE_CONTINUE;
	status_ring=-1;status_ring_tick=0;
	return G_SOURCE_REMOVE;
}
// One amber ring when an app starts capturing, unless GTK animations are
// off. Nothing repeats; the lamp then holds still.
static void status_ring_start_once(void) {
	gboolean allowed=TRUE;
	g_object_get(gtk_widget_get_settings(status_paint),"gtk-enable-animations",&allowed,NULL);
	if(!allowed || !gtk_widget_get_mapped(status_paint)) return;
	status_ring_start=0;status_ring=0;
	if(!status_ring_tick) status_ring_tick=gtk_widget_add_tick_callback(status_paint,status_ring_step,NULL,NULL);
}
void home_dock_status_post(const char *text) {
	if(!status_paint) return;
	int was=status_count;
	gboolean ring=FALSE;
	status_count=0;
	g_auto(GStrv) lines=g_strsplit(text?text:"","\n",-1);
	for(int i=0;lines[i];i++) {
		g_auto(GStrv) f=g_strsplit(lines[i],"\t",3);
		guint n=g_strv_length(f);
		if(n==2 && !strcmp(f[0],"ring")) ring=atoi(f[1])!=0;
		else if(n==3 && !strcmp(f[0],"item") && status_count<STATUS_ITEMS) {
			g_strlcpy(status_label[status_count],f[1],sizeof status_label[0]);
			g_strlcpy(status_app[status_count++],f[2],sizeof status_app[0]);
		} else if(n==2 && !strcmp(f[0],"home"))
			gtk_accessible_update_property(GTK_ACCESSIBLE(status_opener),GTK_ACCESSIBLE_PROPERTY_LABEL,f[1],-1);
		else if(n==2 && !strcmp(f[0],"node"))
			gtk_accessible_update_property(GTK_ACCESSIBLE(status_paint),GTK_ACCESSIBLE_PROPERTY_LABEL,f[1],-1);
	}
	if(!status_count && status_ring_tick) {
		gtk_widget_remove_tick_callback(status_paint,status_ring_tick);
		status_ring_tick=0;status_ring=-1;
	}
	if(!was != !status_count) {
		// The slot appears or goes: telemetry and the Node lane move at once.
		if(output>0) set_home_shape(TRUE);
		if(on_status_changed) on_status_changed();
		apply_shape();
	}
	gtk_widget_queue_draw(status_paint);
	if(ring && status_count) status_ring_start_once();
}

static void ime_redraw(void) {
	if(telemetry && gtk_widget_get_visible(dock)) gtk_widget_queue_draw(telemetry);
	if(node_readout && gtk_widget_get_mapped(node_readout)) gtk_widget_queue_draw(node_readout);
}
static gboolean ime_pulse_step(GtkWidget *w,GdkFrameClock *clock,gpointer data) {
	(void)data;
	gint64 now=gdk_frame_clock_get_frame_time(clock);
	if(!ime_pulse_start) ime_pulse_start=now;
	ime_pulse=(now-ime_pulse_start)/(double)IME_PULSE_US;
	gtk_widget_queue_draw(w);
	if(ime_pulse<1 && gtk_widget_get_mapped(w)) return G_SOURCE_CONTINUE;
	ime_pulse=-1;ime_pulse_tick=0;ime_pulse_widget=NULL;
	gtk_widget_queue_draw(w);
	return G_SOURCE_REMOVE;
}
// One pulse on the visible readout unless GTK animations are off.
static void ime_pulse_once(void) {
	GtkWidget *w=telemetry && gtk_widget_get_mapped(telemetry)?telemetry:
		node_readout && gtk_widget_get_mapped(node_readout)?node_readout:NULL;
	gboolean allowed=TRUE;
	if(w) g_object_get(gtk_widget_get_settings(w),"gtk-enable-animations",&allowed,NULL);
	if(!w || !allowed) return;
	if(ime_pulse_tick) gtk_widget_remove_tick_callback(ime_pulse_widget,ime_pulse_tick);
	ime_pulse_start=0;ime_pulse=0;ime_pulse_widget=w;
	ime_pulse_tick=gtk_widget_add_tick_callback(w,ime_pulse_step,NULL,NULL);
}
// The label Fcitx last reported, its full name for assistive technology,
// and whether a click can switch. An empty label hides the keycap and
// returns its space to the clock column.
void home_dock_input_method_post(const char *label,const char *accessible,int switchable) {
	if(!dock) return;
	char next[sizeof ime_label];
	g_strlcpy(next,label?label:"",sizeof next);
	gboolean had=*ime_label!=0,changed=strcmp(next,ime_label)!=0;
	g_strlcpy(ime_label,next,sizeof ime_label);
	gtk_accessible_update_property(GTK_ACCESSIBLE(ime_opener),GTK_ACCESSIBLE_PROPERTY_LABEL,accessible?accessible:"",-1);
	gtk_widget_set_sensitive(ime_opener,switchable!=0);
	if(had!=(*ime_label!=0)) apply_shape();
	if(changed && had && *ime_label) ime_pulse_once();
	if(!*ime_label && ime_pulse_tick) {
		gtk_widget_remove_tick_callback(ime_pulse_widget,ime_pulse_tick);
		ime_pulse_tick=0;ime_pulse=-1;ime_pulse_widget=NULL;
	}
	ime_redraw();
}

static void paint_node_telemetry(GtkDrawingArea *a,cairo_t *cr,int w,int h,gpointer data) {
	(void)data;
	const int left=11+(w>=HEALTH_MIN_WIDTH?HEALTH_SPAN:0);
	if(w>=NODE_TELEMETRY_FULL_WIDTH) {
		// Center the readouts themselves, without reserving a headline.
		cairo_save(cr);
		cairo_translate(cr,0,(h-47)*.5);
		paint_telemetry(a,cr,w,h,GINT_TO_POINTER(1));
		cairo_restore(cr);
	} else {
		PangoLayout *layout=pango_cairo_create_layout(cr);
		char buf[32];
		const int cpu=node_reactor?(node_cpu>=0?(int)lround(node_cpu):-1):home_cpu;
		const double ram_used=node_reactor?node_ram:home_ram_used;
		double y=(h-51)*.5;
		if(cpu>=0) g_snprintf(buf,sizeof buf,"CPU %d%%",cpu); else g_strlcpy(buf,"CPU —",sizeof buf);
		text_at(cr,layout,left,y+7,buf,9,PANGO_WEIGHT_SEMIBOLD,shell.text);
		if(ram_total>0) g_snprintf(buf,sizeof buf,"RAM %.0f%%",100*ram_used/ram_total);
		else g_strlcpy(buf,"RAM —",sizeof buf);
		text_at(cr,layout,left,y+20,buf,9,PANGO_WEIGHT_MEDIUM,shell.text);
		if(w>=211) text_at(cr,layout,left,y+33,network_known?"NET active":"NET —",9,PANGO_WEIGHT_MEDIUM,shell.text);
		text_at(cr,layout,w-43,y+9,clock_label,12,PANGO_WEIGHT_BOLD,shell.text);
		text_at(cr,layout,w-40,y+28,date_label,9,PANGO_WEIGHT_MEDIUM,shell.text);
		g_object_unref(layout);
	}
	if(w>=HEALTH_MIN_WIDTH) {
		cairo_save(cr);
		cairo_translate(cr,10,(h-HEALTH_LAMP_SIZE)*.5);
		cairo_new_path(cr);
		paint_health(a,cr,HEALTH_LAMP_SIZE,HEALTH_LAMP_SIZE,NULL);
		cairo_restore(cr);
	}
}
GtkWidget *home_node_telemetry_new(void) {
	node_readout=gtk_drawing_area_new();
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(node_readout),paint_node_telemetry,NULL,NULL);
	gtk_widget_set_can_target(node_readout,FALSE);
	gtk_accessible_update_property(GTK_ACCESSIBLE(node_readout),GTK_ACCESSIBLE_PROPERTY_LABEL,"System telemetry",-1);
	return node_readout;
}

void home_dock_node_reactor(gboolean known,double cpu_percent,double ram_gib) {
	if(node_reactor==known && node_cpu==cpu_percent && node_ram==ram_gib) return;
	if(node_readout && node_reactor!=known)
		gtk_accessible_update_property(GTK_ACCESSIBLE(node_readout),GTK_ACCESSIBLE_PROPERTY_LABEL,
			known?"Node telemetry":"System telemetry",-1);
	node_reactor=known;node_cpu=cpu_percent;node_ram=ram_gib;
	if(node_readout && gtk_widget_get_mapped(node_readout)) gtk_widget_queue_draw(node_readout);
	if(telemetry && dock && gtk_widget_get_visible(dock) && mode_target>0) gtk_widget_queue_draw(telemetry);
}

void home_dock_sample(int busy,const int *values,int n,double used,double total,double rx,double tx_,
		gboolean known,int level,int health_cpu,const char *clock,const char *date) {
	home_cpu=busy;ncpu=CLAMP(n,0,(int)G_N_ELEMENTS(cores));
	if(ncpu) memcpy(cores,values,ncpu*sizeof(int));
	home_ram_used=used;ram_total=total;down=rx;up=tx_;network_known=known;
	if(!health_lamp) return;
	level=CLAMP(level,HEALTH_UNKNOWN,HEALTH_CRITICAL);
	if((int)health!=level) {
		health=level;health_started=0;health_phase=0;
		gtk_widget_queue_draw(health_lamp);
	}
	update_health_tick(health_lamp,NULL);
	static const char *status[]={"No data","Normal","High","Very high"};
	char cpu_text[16]="—",ram_text[16]="—",hint[96];
	if(health_cpu>=0) g_snprintf(cpu_text,sizeof cpu_text,"%d%%",health_cpu);
	if(total>0) g_snprintf(ram_text,sizeof ram_text,"%.1f%%",100*used/total);
	g_snprintf(hint,sizeof hint,"%s · CPU %s (10 s) · RAM %s",status[health],cpu_text,ram_text);
	gtk_accessible_update_property(GTK_ACCESSIBLE(health_lamp),GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,hint,-1);
	g_strlcpy(clock_label,clock,sizeof clock_label);g_strlcpy(date_label,date,sizeof date_label);
	if(known){
		if(nnet==(int)G_N_ELEMENTS(rx_history)) {
			memmove(rx_history,rx_history+1,(nnet-1)*sizeof(double));
			memmove(tx_history,tx_history+1,(nnet-1)*sizeof(double));
			nnet--;
		}
		rx_history[nnet]=rx;tx_history[nnet++]=tx_;
	} else nnet=0;
	readout_describe();
	if(gtk_widget_get_visible(dock)) gtk_widget_queue_draw(telemetry);
	if(node_readout && gtk_widget_get_mapped(node_readout)) gtk_widget_queue_draw(node_readout);
}
