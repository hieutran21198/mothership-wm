// Exercise the production retained strip rasterizer without a display.
#include "../window-chrome.c"
#include "../group-chrome.h"
#include <assert.h>
#include <stdio.h>

static uint32_t sample(struct chrome_pixels *strip, double x, double y, double scale) {
 cairo_surface_t *s=strip->image;
 unsigned char *row=cairo_image_surface_get_data(s)+(int)(y*scale)*cairo_image_surface_get_stride(s);
 return ((uint32_t *)row)[(int)(x*scale)];
}

static unsigned alpha_at(struct chrome_pixels *strip, double x, double y, double scale, int mirror) {
 cairo_surface_t *s=strip->image;
 int column=(int)(x*scale);
 if(mirror) column=cairo_image_surface_get_width(s)-1-column;
 unsigned char *row=cairo_image_surface_get_data(s)+(int)(y*scale)*cairo_image_surface_get_stride(s);
 return ((uint32_t *)row)[column]>>24;
}

static double tone(uint32_t pixel) {
 return (((pixel>>16)&255)*.2126+((pixel>>8)&255)*.7152+(pixel&255)*.0722)/255.;
}

static void check_group_minimize(void) {
 struct wlr_scene *scene=wlr_scene_create();
 assert(scene);
 struct group_chrome *group=group_chrome_create(&scene->tree);
 assert(group);
 const double scales[]={1,1.5,2};
 for(size_t i=0;i<sizeof scales/sizeof scales[0];i++) {
  group_chrome_place(group,0,0,420,300,scales[i],1,true);
  assert(group_chrome_minimize_at(group,378,22));
  assert(group_chrome_minimize_at(group,392,22));
  assert(group_chrome_minimize_at(group,405,22));
  assert(!group_chrome_minimize_at(group,376,22));
  assert(!group_chrome_minimize_at(group,407,22));
 }
 group_chrome_destroy(group);
 wlr_scene_node_destroy(&scene->tree.node);
}

static void check_chrome_hit(void) {
 struct wlr_scene *scene=wlr_scene_create();
 assert(scene);
 struct window_chrome *chrome=window_chrome_create(&scene->tree);
 assert(chrome);
 window_chrome_update(chrome,420,300,1,"Dev",false,false,true,false,false,false,true,true,true,NULL);
 window_chrome_show(chrome,true);
 assert(window_chrome_hit_at(chrome,80,22)==WINDOW_CHROME_TITLE);
 assert(window_chrome_hit_at(chrome,80,WINDOW_CHROME_TOP+2)==WINDOW_CHROME_FRAME);
 assert(window_chrome_hit_at(chrome,6,150)==WINDOW_CHROME_FRAME);
 assert(window_chrome_hit_at(chrome,414,150)==WINDOW_CHROME_FRAME);
 assert(window_chrome_hit_at(chrome,200,286)==WINDOW_CHROME_FRAME);
 assert(window_chrome_hit_at(chrome,410,290)==WINDOW_CHROME_RESIZE);
 assert(window_chrome_hit_at(chrome,1,1)==WINDOW_CHROME_NONE);
 assert(window_chrome_hit_at(chrome,200,150)==WINDOW_CHROME_NONE);
 struct wlr_box clip={0,0,220,300};
 window_chrome_clip(chrome,&clip);
 assert(window_chrome_hit_at(chrome,6,150)==WINDOW_CHROME_FRAME);
 assert(window_chrome_hit_at(chrome,414,150)==WINDOW_CHROME_NONE);
 window_chrome_clip(chrome,NULL);
 // Bezel-only: the client header starts below a side-width top bezel, and
 // the WM claims no title or controls above it.
 window_chrome_update(chrome,420,300,1,"Dev",true,false,true,false,false,false,true,true,false,NULL);
 assert(window_chrome_hit_at(chrome,80,6)==WINDOW_CHROME_FRAME);
 assert(window_chrome_hit_at(chrome,80,WINDOW_CHROME_EDGE+2)==WINDOW_CHROME_FRAME);
 assert(window_chrome_hit_at(chrome,80,22)==WINDOW_CHROME_NONE);
 assert(window_chrome_hit_at(chrome,392,22)==WINDOW_CHROME_NONE);
 assert(window_chrome_maximize_box(chrome).width==0);
 assert(window_chrome_hit_at(chrome,410,290)==WINDOW_CHROME_RESIZE);
 window_chrome_destroy(chrome);
 wlr_scene_node_destroy(&scene->tree.node);
}

// The media deck grows the footer by one row; its controls hit inside the
// pocket and hiding it returns the footer to the plain key guide.
static void check_media_deck(void) {
 struct wlr_scene *scene=wlr_scene_create();
 assert(scene);
 struct window_chrome *chrome=window_chrome_create(&scene->tree);
 assert(chrome);
 const long long now=window_chrome_now_ms();
 struct window_media m={.shown=true,.playing=true,.caps=15,.title="Track",.artist="Artist",
  .position_ms=60000,.length_ms=300000,.sampled_ms=now};
 window_chrome_media(chrome,&m);
 const double scales[]={1,1.5,2};
 for(size_t i=0;i<sizeof scales/sizeof scales[0];i++) {
  window_chrome_update(chrome,600,400,scales[i],"Player",true,false,true,false,false,false,true,true,true,"Meta + Q Close");
  window_chrome_show(chrome,true);
  assert(chrome->strips[DECK].pixels_w==(int)ceil(576*scales[i]));
  // Pocket: x 12..588, y 338..372. Keys sit left of the time slot.
  assert(window_chrome_hit_at(chrome,440,354)==WINDOW_CHROME_MEDIA_PREVIOUS);
  assert(window_chrome_hit_at(chrome,466,354)==WINDOW_CHROME_MEDIA_TOGGLE);
  assert(window_chrome_hit_at(chrome,492,354)==WINDOW_CHROME_MEDIA_NEXT);
  assert(window_chrome_hit_at(chrome,200,369)==WINDOW_CHROME_MEDIA_SEEK);
  assert(window_chrome_hit_at(chrome,200,350)==WINDOW_CHROME_FRAME);
  assert(window_chrome_hit_at(chrome,200,330)==WINDOW_CHROME_FRAME);
  assert(window_chrome_hit_at(chrome,200,320)==WINDOW_CHROME_NONE);
  assert(window_chrome_hit_at(chrome,590,390)==WINDOW_CHROME_RESIZE);
  assert(window_chrome_media_seek(chrome,50)==0 && window_chrome_media_seek(chrome,582)==1);
  // Bands, then sub-bass and kick bytes.
  const unsigned char levels[WINDOW_MEDIA_BANDS+2]={255,128,64,[WINDOW_MEDIA_BANDS]=200,[WINDOW_MEDIA_BANDS+1]=255};
  window_chrome_media_levels(chrome,levels,WINDOW_MEDIA_BANDS+2);
  assert(chrome->media.level_count==WINDOW_MEDIA_BANDS && chrome->media.kick==1);
  assert(chrome->media.bass>.78 && chrome->media.bass<.79);
  window_chrome_media_tick(chrome);
  // Hover and drag on the seek line, a volume readout and a key light all
  // repaint the deck alone.
  window_chrome_media_pointer(chrome,.5,false);
  window_chrome_media_pointer(chrome,1.4,true);
  assert(chrome->media.pointer==1 && chrome->media.dragging);
  window_chrome_media_pointer(chrome,-3,true);
  assert(chrome->media.pointer==-1 && !chrome->media.dragging);
  window_chrome_media_volume(chrome,64,false,now+1200);
  window_chrome_media_flash(chrome,WINDOW_CHROME_MEDIA_NEXT,now+220);
  window_chrome_media_refresh(chrome);
  assert(window_chrome_media_contains(chrome,200,350) && !window_chrome_media_contains(chrome,200,330));
 }
 // Vivid artwork tints the glass; grey artwork does not.
 unsigned char art[4*4*4];
 for(int i=0;i<16;i++) {art[i*4]=0x30;art[i*4+1]=0x20;art[i*4+2]=0xa0;art[i*4+3]=0xff;}
 window_chrome_media_art(chrome,art,4,4);
 assert(chrome->media.tinted && (chrome->media.tint>>16)>(chrome->media.tint&255));
 for(int i=0;i<16;i++) art[i*4]=art[i*4+1]=art[i*4+2]=0x80;
 window_chrome_media_art(chrome,art,4,4);
 assert(!chrome->media.tinted);
 window_chrome_media_art(chrome,NULL,0,0);
 assert(!chrome->media.tinted);
 // A source without skip or seek keeps play and pause only.
 m.caps=WINDOW_MEDIA_CAN_TOGGLE;
 window_chrome_media(chrome,&m);
 assert(window_chrome_hit_at(chrome,440,354)==WINDOW_CHROME_FRAME);
 assert(window_chrome_hit_at(chrome,200,369)==WINDOW_CHROME_FRAME);
 assert(window_chrome_media_seek(chrome,200)<0);
 // A narrow frame keeps the play key.
 window_chrome_update(chrome,200,400,1,"Player",true,false,true,false,false,false,true,true,true,NULL);
 assert(window_chrome_hit_at(chrome,12+176-6-12,354)==WINDOW_CHROME_MEDIA_TOGGLE);
 // Hiding the deck returns the footer to the key guide.
 m.shown=false;
 window_chrome_media(chrome,&m);
 window_chrome_update(chrome,600,400,1,"Player",true,false,true,false,false,false,true,true,true,NULL);
 assert(chrome->strips[DECK].pixels_w==0);
 assert(window_chrome_hit_at(chrome,440,354)==WINDOW_CHROME_NONE);
 assert(window_chrome_hit_at(chrome,200,380)==WINDOW_CHROME_FRAME);
 window_chrome_destroy(chrome);
 wlr_scene_node_destroy(&scene->tree.node);
}

int main(int argc, char **argv) {
 if(argc!=5) return 2;
 shell=(struct shell_palette){.machined=true,.fasteners=true,.grain=true,
  .metal=0xded2b9,.metal_ink=0x28291f,.glass=0x23261c,.text=0xf5e3bb,.edge=0xa49a81,
  .header_ink=0xf2f3e8,.active_ink=0x242b25,.focus=0x99dbd4,.focus_metal=0x2c7a76,
  .accent=0xffc766,.primary=0xb4480f}; // theme-lint: allow test palette
 shell.active_header=strtoul(argv[1],NULL,16);
 shell.header=strtoul(argv[2],NULL,16);
 shell.member_edge=strtoul(argv[3],NULL,16);
 shell.well=strtoul(argv[4],NULL,16);
 shell_fonts("Sans","Sans");
 assert(tone(shell.active_header)>tone(shell.header) && shell.member_edge!=shell.well);
 const uint32_t mark=0xff000000u|shell.focus_metal;
 for(int focused=0;focused<2;focused++) {
  for(int scale=1;scale<=2;scale++) {
   struct window_chrome c={.w=scale==1?360:1440,.h=720,.scale=scale,.header=true,
    .small_actions=true,.focused=focused,.title="Atlas",.hints="Meta+Q Close"};
   struct wlr_box top={0,0,c.w,WINDOW_CONTENT_TOP};
   struct chrome_pixels *strip=draw_strip(&c,top,TOP);
   assert(strip);
   // The focused frame is the lit title metal; an unfocused one is the dark header.
   double title=tone(sample(strip,c.w/2,20,scale));
   assert(focused?title>.6:title<.45);
   // The lit title metal already marks focus, so no inlay is drawn.
   assert(sample(strip,c.w/2,3.4,scale)!=mark);
   assert(sample(strip,7,7,scale)!=mark);
   // The member cut is drawn, not scaled: equal runs on both axes at every
   // output scale, mirrored on both top corners.
   for(int side=0;side<2;side++) {
    assert(alpha_at(strip,1,3,scale,side)==0 && alpha_at(strip,3,1,scale,side)==0);
    assert(alpha_at(strip,4.5,5.5,scale,side)==255 && alpha_at(strip,5.5,4.5,scale,side)==255);
   }
   wlr_buffer_drop(&strip->buffer);
  }
 }
 // A pack whose focused and unfocused frames share one tone keeps the inlay:
 // a centered dash run on the edge, with gaps showing the metal.
 const unsigned lit=shell.active_header;
 shell.active_header=shell.header;
 for(int focused=0;focused<2;focused++) {
  struct window_chrome c={.w=360,.h=720,.scale=1,.header=true,.small_actions=true,.focused=focused,
   .title="Atlas",.hints="Meta+Q Close"};
  struct chrome_pixels *strip=draw_strip(&c,(struct wlr_box){0,0,c.w,WINDOW_CONTENT_TOP},TOP);
  assert(strip);
  assert((sample(strip,c.w/2,3.4,1)==mark)==(focused!=0));
  assert(sample(strip,c.w/2-6,3.4,1)!=mark);
  wlr_buffer_drop(&strip->buffer);
 }
 shell.active_header=lit;
 // A bezel-only frame shows the opening's well where a header would be lit.
 for(int focused=0;focused<2;focused++) {
  struct window_chrome c={.w=360,.h=720,.scale=1,.focused=focused,.title="Atlas"};
  struct chrome_pixels *strip=draw_strip(&c,(struct wlr_box){0,0,c.w,WINDOW_CONTENT_EDGE},TOP);
  assert(strip);
  assert(tone(sample(strip,c.w/2,WINDOW_CHROME_EDGE+2,1))<.45);
  wlr_buffer_drop(&strip->buffer);
 }
 check_group_minimize();
 check_chrome_hit();
 check_media_deck();
 puts("Verified member frames at 1x and 2x, Atlas group key hit bounds and media deck hits at 1x, 1.5x and 2x.");
}
