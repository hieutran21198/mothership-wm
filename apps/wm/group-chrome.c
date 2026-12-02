//go:build linux && cgo && wlroots

#include "../../internal/shellpaint/paint.h"
#include "group-chrome.h"
#include <cairo.h>
#include <drm_fourcc.h>
#include <math.h>
#include <pango/pangocairo.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <wlr/interfaces/wlr_buffer.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/util/box.h>

enum { GROUP_CUT=10, GROUP_BUTTON_SIZE=24, GROUP_BUTTON_EDGE=16 };
enum { DIVIDER_GRIP_WIDTH=22, DIVIDER_GRIP_LENGTH=28 };
struct group_strip { struct wlr_scene_buffer *image; };
struct group_chrome {
	struct wlr_scene_tree *tree,*divider_tree;
	struct group_strip strips[4];
 struct wlr_scene_buffer *well;
	struct wlr_scene_buffer *grips[2];
	int w,h;
	double scale,grip_scale;
	unsigned number,theme_generation,grip_generation;
	bool focused;
};
struct group_pixels { struct wlr_buffer buffer; cairo_surface_t *surface; };
static bool read_pixels(struct wlr_buffer *b,uint32_t flags,void **data,uint32_t *fmt,size_t *stride) {
	if(flags&WLR_BUFFER_DATA_PTR_ACCESS_WRITE)return false;
	struct group_pixels *p=wl_container_of(b,p,buffer);
	*data=cairo_image_surface_get_data(p->surface);
	*fmt=DRM_FORMAT_ARGB8888;
	*stride=cairo_image_surface_get_stride(p->surface);
	return true;
}
static void read_end(struct wlr_buffer *b) {(void)b;}
static void pixels_drop(struct wlr_buffer *b) {
	struct group_pixels *p=wl_container_of(b,p,buffer);
	cairo_surface_destroy(p->surface);free(p);
}
static const struct wlr_buffer_impl pixels_impl={
	.destroy=pixels_drop,.begin_data_ptr_access=read_pixels,.end_data_ptr_access=read_end,
};

static struct group_pixels *create_pixels(int width,int height) {
	struct group_pixels *p=calloc(1,sizeof(*p));
	if(!p)return NULL;
	p->surface=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,width,height);
	if(cairo_surface_status(p->surface)!=CAIRO_STATUS_SUCCESS) {
		cairo_surface_destroy(p->surface);free(p);return NULL;
	}
	return p;
}

static struct group_pixels *finish_pixels(struct group_pixels *p,cairo_t *cr,int width,int height) {
	bool ok=cairo_status(cr)==CAIRO_STATUS_SUCCESS;
	cairo_destroy(cr);
	if(!ok){cairo_surface_destroy(p->surface);free(p);return NULL;}
	cairo_surface_flush(p->surface);
	wlr_buffer_init(&p->buffer,&pixels_impl,width,height);
	return p;
}

static void contour(cairo_t *cr,int w,int h,double inset,int cut) {
	double a=inset,b=w-inset,c=h-inset;
	cairo_new_path(cr);
	cairo_move_to(cr,a+cut,a);cairo_line_to(cr,b-cut,a);
	cairo_line_to(cr,b,a+cut);cairo_line_to(cr,b,c-cut);
	cairo_line_to(cr,b-cut,c);cairo_line_to(cr,a+cut,c);
	cairo_line_to(cr,a,c-cut);cairo_line_to(cr,a,a+cut);cairo_close_path(cr);
}
static struct wlr_box minimize_box(const struct group_chrome *g) {
	int x=g->w-GROUP_BUTTON_EDGE-GROUP_BUTTON_SIZE;
	int y=(GROUP_FRAME_RAIL-GROUP_BUTTON_SIZE)/2;
	if(shell.machined)
		return (struct wlr_box){x-3,y,GROUP_BUTTON_SIZE+6,GROUP_BUTTON_SIZE+1};
	return (struct wlr_box){x,y,GROUP_BUTTON_SIZE,GROUP_BUTTON_SIZE};
}
static PangoFontMap *group_font_map;

bool group_chrome_add_font(const char *path) {
	if(!group_font_map) group_font_map=pango_cairo_font_map_new();
	return pango_font_map_add_font_file(group_font_map,path,NULL);
}

void group_chrome_clear_fonts(void) {
	g_clear_object(&group_font_map);
}

static void text(cairo_t *cr,const char *value,const char *font,double size,int x,int y,int max) {
	PangoLayout *p;
	if(group_font_map) {
		PangoContext *context=pango_font_map_create_context(group_font_map);
		pango_cairo_update_context(cr,context);
		p=pango_layout_new(context);
		g_object_unref(context);
	} else p=pango_cairo_create_layout(cr);
	PangoFontDescription *d=pango_font_description_new();
	pango_font_description_set_family(d,font);
	pango_font_description_set_absolute_size(d,size*PANGO_SCALE);
	pango_layout_set_font_description(p,d);
	pango_layout_set_single_paragraph_mode(p,true);
	pango_layout_set_width(p,max*PANGO_SCALE);
	pango_layout_set_ellipsize(p,PANGO_ELLIPSIZE_END);
	pango_layout_set_text(p,value,-1);
	cairo_move_to(cr,x,y);pango_cairo_show_layout(cr,p);
	pango_font_description_free(d);g_object_unref(p);
}

static void paint_minimize(cairo_t *cr,struct wlr_box box) {
	cairo_save(cr);
	unsigned glyph=shell.metal_ink;
	if(shell.machined) glyph=shell_key(cr,box.x,box.y,box.width,box.height,3.5,0);
	cairo_translate(cr,box.x+box.width*.5,box.y+box.height*.5-(shell.machined?1.5:0));
	shell_ink(cr,glyph,1);
	cairo_set_line_width(cr,1.25);
	cairo_set_line_cap(cr,CAIRO_LINE_CAP_SQUARE);
	cairo_move_to(cr,-5,2);cairo_line_to(cr,5,2);
	cairo_stroke(cr);
	cairo_restore(cr);
}

static struct group_pixels *paint(struct group_chrome *g,struct wlr_box b,bool header) {
	int pw=ceil(b.width*g->scale),ph=ceil(b.height*g->scale);
	struct group_pixels *p=create_pixels(pw,ph);
	if(!p)return NULL;
	cairo_t *cr=cairo_create(p->surface);
	cairo_scale(cr,g->scale,g->scale);cairo_translate(cr,-b.x,-b.y);
	if(shell.machined) {
		// A machined plate around the recessed well that holds the members.
		struct shell_point outer[8],inner[4];
		shell_octagon(outer,.5,.5,g->w-1,g->h-1,GROUP_CUT);
		shell_box(inner,GROUP_FRAME_PAD,GROUP_FRAME_RAIL,g->w-2*GROUP_FRAME_PAD,
			g->h-GROUP_FRAME_RAIL-GROUP_FRAME_PAD);
		shell_metal(cr,outer,8,inner,4,shell.metal,4,0);
		shell_contour(cr,inner,4,0);
		shell_ink(cr,shell.well,1);
		cairo_fill(cr);
		shell_inner_shadow(cr,inner,4,8,.6);
	} else {
		contour(cr,g->w,g->h,.5,GROUP_CUT);
		shell_ink(cr,shell.edge,g->focused?.83:.52);
		cairo_set_line_width(cr,1);cairo_stroke(cr);
	}
	if(header) {
		char name[32];
		struct wlr_box button=minimize_box(g);
		int title_end=button.x-GROUP_BUTTON_EDGE;
		if(shell.machined) {
			// Fastener, group mark, then the engraved name.
			const double mid=GROUP_FRAME_RAIL*.5;
			int x=GROUP_BUTTON_EDGE;
			if(shell.fasteners) {
				shell_fastener(cr,x+4,mid,4.4,true);
				x+=22;
			}
			cairo_rectangle(cr,x+.5,mid-7.5,18,15);
			shell_ink(cr,shell_mix(shell.metal,SHELL_BLACK,.5),1);
			cairo_set_line_width(cr,1);cairo_stroke(cr);
			cairo_rectangle(cr,x+4,mid-5,4,10);cairo_rectangle(cr,x+11,mid-5,4,10);
			shell_ink(cr,shell_mix(shell.metal,SHELL_BLACK,.62),1);cairo_fill(cr);
			x+=30;
			snprintf(name,sizeof(name),"Group %02u",g->number);
			cairo_set_source_rgba(cr,1,1,1,.6);
			text(cr,name,shell_display_font,19,x,(int)mid-11,title_end-x);
			shell_ink(cr,shell.metal_ink,1);
			text(cr,name,shell_display_font,19,x,(int)mid-12,title_end-x);
		} else {
			snprintf(name,sizeof(name),"GROUP %02u",g->number);
			shell_ink(cr,shell.metal_ink,1);
			text(cr,name,shell_display_font,15,GROUP_BUTTON_EDGE,12,title_end-GROUP_BUTTON_EDGE);
		}
		paint_minimize(cr,button);
	}
	return finish_pixels(p,cr,pw,ph);
}

static bool paint_grip(struct wlr_scene_buffer *grip,int width,int height,double scale,bool columns) {
	int pw=ceil(width*scale),ph=ceil(height*scale);
	struct group_pixels *p=create_pixels(pw,ph);
	if(!p)return false;
	cairo_t *cr=cairo_create(p->surface);
	cairo_scale(cr,(double)pw/width,(double)ph/height);
	for(int offset=-6;offset<=6;offset+=6) {
		double x=width*.5+(columns?0:offset),y=height*.5+(columns?offset:0);
		cairo_arc(cr,x,y,2,0,2*M_PI);
		shell_ink(cr,shell.focus,.92);
		cairo_fill_preserve(cr);
		shell_ink(cr,shell.well,.85);
		cairo_set_line_width(cr,1);
		cairo_stroke(cr);
	}
	if(!finish_pixels(p,cr,pw,ph))return false;
	wlr_scene_buffer_set_dest_size(grip,width,height);
	wlr_scene_buffer_set_buffer(grip,&p->buffer);
	wlr_buffer_drop(&p->buffer);
	return true;
}

static bool header_accepts_input(struct wlr_scene_buffer *buffer,double *sx,double *sy) {
	const struct group_chrome *g=buffer->node.data;
	return *sy>=GROUP_FRAME_RAIL || group_chrome_minimize_at(g,*sx,*sy);
}

static bool well_accepts_input(struct wlr_scene_buffer *buffer, double *x, double *y) {
 (void)buffer; (void)x; (void)y; return false;
}

struct group_chrome *group_chrome_create(struct wlr_scene_tree *parent) {
	struct group_chrome *g=calloc(1,sizeof(*g));if(!g)return NULL;
	g->tree=wlr_scene_tree_create(parent);
	if(!g->tree){free(g);return NULL;}
	if(shell.machined){
  struct group_pixels *pixel = create_pixels(1, 1);
  if (pixel) {
   cairo_t *cr = cairo_create(pixel->surface);
   shell_ink(cr, shell.well, 1);
   cairo_paint(cr);
   if (finish_pixels(pixel, cr, 1, 1)) {
    g->well = wlr_scene_buffer_create(g->tree, &pixel->buffer);
    wlr_buffer_drop(&pixel->buffer);
   }
  }
  if (!g->well) { group_chrome_destroy(g); return NULL; }
  g->well->point_accepts_input = well_accepts_input;
 }
 for(int i=0;i<4;i++) {
  g->strips[i].image=wlr_scene_buffer_create(g->tree,NULL);
		if(!g->strips[i].image){group_chrome_destroy(g);return NULL;}
	}
	g->divider_tree=wlr_scene_tree_create(parent);
	if(!g->divider_tree){group_chrome_destroy(g);return NULL;}
	for(int i=0;i<2;i++) {
		g->grips[i]=wlr_scene_buffer_create(g->divider_tree,NULL);
		if(!g->grips[i]){group_chrome_destroy(g);return NULL;}
	}
	g->strips[0].image->node.data=g;
	g->strips[0].image->point_accepts_input=header_accepts_input;
	wlr_scene_node_set_enabled(&g->tree->node,false);
	wlr_scene_node_set_enabled(&g->divider_tree->node,false);
	return g;
}
void group_chrome_destroy(struct group_chrome *g) {
	if(!g)return;
	if(g->divider_tree)wlr_scene_node_destroy(&g->divider_tree->node);
	wlr_scene_node_destroy(&g->tree->node);
	free(g);
}
struct wlr_scene_tree *group_chrome_tree(struct group_chrome *g){return g?g->tree:NULL;}
struct wlr_scene_tree *group_chrome_divider_tree(struct group_chrome *g){return g->divider_tree;}
void group_chrome_place(struct group_chrome *g,int x,int y,int w,int h,double scale,
		unsigned number,bool focus) {
	if(!g || w<260 || h<GROUP_FRAME_TOP+20)return;
	wlr_scene_node_set_position(&g->tree->node,x,y);
	wlr_scene_node_set_enabled(&g->tree->node,true);
	if(g->theme_generation==shell_generation && g->w==w && g->h==h &&
			g->scale==scale && g->number==number && g->focused==focus)return;
	g->theme_generation=shell_generation;
	g->w=w;g->h=h;g->scale=scale;g->number=number;g->focused=focus;
	if(g->well){wlr_scene_node_set_position(&g->well->node,GROUP_FRAME_PAD,GROUP_FRAME_RAIL);wlr_scene_buffer_set_dest_size(g->well,w-2*GROUP_FRAME_PAD,h-GROUP_FRAME_RAIL-GROUP_FRAME_PAD);}
 const int cap=GROUP_FRAME_PAD+1;
	struct wlr_box boxes[]={{0,0,w,GROUP_FRAME_TOP},{0,h-cap,w,cap},
		{0,GROUP_FRAME_TOP,cap,h-GROUP_FRAME_TOP-cap},
		{w-cap,GROUP_FRAME_TOP,cap,h-GROUP_FRAME_TOP-cap}};
	for(int i=0;i<4;i++) {
		struct group_pixels *p=paint(g,boxes[i],i==0);if(!p)continue;
		struct wlr_scene_buffer *b=g->strips[i].image;
		wlr_scene_node_set_position(&b->node,boxes[i].x,boxes[i].y);
		wlr_scene_buffer_set_dest_size(b,boxes[i].width,boxes[i].height);
		wlr_scene_buffer_set_buffer(b,&p->buffer);wlr_buffer_drop(&p->buffer);
	}
}

void group_chrome_place_dividers(struct group_chrome *g,const struct rect tiles[FLOW_GROUP_MAX],
		int count,double scale) {
	wlr_scene_node_set_enabled(&g->divider_tree->node,count>=2);
	if(count<2)return;
	if((g->grip_scale!=scale || g->grip_generation!=shell_generation) &&
			paint_grip(g->grips[0],DIVIDER_GRIP_WIDTH,DIVIDER_GRIP_LENGTH,scale,true) &&
			paint_grip(g->grips[1],DIVIDER_GRIP_LENGTH,DIVIDER_GRIP_WIDTH,scale,false)) {
		g->grip_scale=scale;
		g->grip_generation=shell_generation;
	}
	struct rect columns=flow_group_divider(tiles,count,GROUP_DIVIDER_COLUMNS);
	int column_span=count==4?tiles[0].height:columns.height;
	wlr_scene_node_set_position(&g->grips[0]->node,
		columns.x+(columns.width-DIVIDER_GRIP_WIDTH)/2,columns.y+(column_span-DIVIDER_GRIP_LENGTH)/2);
	wlr_scene_node_set_enabled(&g->grips[1]->node,count>=3);
	if(count>=3) {
		struct rect rows=flow_group_divider(tiles,count,GROUP_DIVIDER_ROWS);
		wlr_scene_node_set_position(&g->grips[1]->node,
			rows.x+(rows.width-DIVIDER_GRIP_LENGTH)/2,rows.y+(rows.height-DIVIDER_GRIP_WIDTH)/2);
	}
}

enum group_divider group_chrome_divider_at(const struct group_chrome *g,const struct wlr_scene_node *node) {
	if(node==&g->grips[0]->node)return GROUP_DIVIDER_COLUMNS;
	if(node==&g->grips[1]->node)return GROUP_DIVIDER_ROWS;
	return GROUP_DIVIDER_NONE;
}

bool group_chrome_owns_node(const struct group_chrome *g,const struct wlr_scene_node *n) {
	return g && n && n->parent==g->tree;
}
bool group_chrome_minimize_at(const struct group_chrome *g,double x,double y) {
	struct wlr_box box=minimize_box(g);
	return wlr_box_contains_point(&box,x,y);
}
