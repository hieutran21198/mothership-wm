// Exercise the production retained strip rasterizer without a display.
#include "../window-chrome.c"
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

static struct window_frame frame(int w,int h,const char *name) {
 return (struct window_frame){.width=w,.height=h,.scale=1,.name=name,.focused=true,.lit=true,
  .float_action=true,.minimize=true,.resizable=true};
}

// The last member of a group carries the group's number and Minimize, and its
// share of the hull has a cut only at the group's own corner.
static void check_group_member(void) {
 struct wlr_scene *scene=wlr_scene_create();
 struct window_chrome *chrome=window_chrome_create(&scene->tree);
 assert(scene && chrome);
 const double scales[]={1,1.5,2};
 for(size_t i=0;i<sizeof scales/sizeof scales[0];i++) {
  struct window_frame f=frame(420,300,"Notes");
  f.scale=scales[i];f.float_action=f.minimize=f.resizable=false;f.small_actions=true;f.group=2;
  f.hull_x=-414;f.hull_w=834;f.hull_h=300;
  window_chrome_update(chrome,&f);
  window_chrome_show(chrome,true);
  assert(window_chrome_hit_at(chrome,393,286)==WINDOW_CHROME_GROUP_MINIMIZE);
  assert(window_chrome_hit_at(chrome,370,286)==WINDOW_CHROME_TITLE);
  assert(window_chrome_hit_at(chrome,287,286)==WINDOW_CHROME_CLOSE);
  assert(window_chrome_hit_at(chrome,261,286)==WINDOW_CHROME_MAXIMIZE);
  assert(window_chrome_hit_at(chrome,240,286)==WINDOW_CHROME_TITLE);
  // Square where the metal continues into the neighbour.
  assert(window_chrome_hit_at(chrome,1,1)==WINDOW_CHROME_TITLE);
  assert(window_chrome_hit_at(chrome,1,298)==WINDOW_CHROME_TITLE);
  assert(window_chrome_hit_at(chrome,419,1)==WINDOW_CHROME_NONE);
 }
 window_chrome_destroy(chrome);
 wlr_scene_node_destroy(&scene->tree.node);
}

static void check_chrome_hit(void) {
 struct wlr_scene *scene=wlr_scene_create();
 assert(scene);
 struct window_chrome *chrome=window_chrome_create(&scene->tree);
 assert(chrome);
 struct window_frame f=frame(420,300,"Dev");
 f.focused=f.lit=false;
 window_chrome_update(chrome,&f);
 window_chrome_show(chrome,true);
 // Both slim edges move the window; the lower one holds the actions.
 assert(window_chrome_hit_at(chrome,80,3)==WINDOW_CHROME_TITLE);
 assert(window_chrome_hit_at(chrome,80,290)==WINDOW_CHROME_TITLE);
 assert(window_chrome_hit_at(chrome,3,150)==WINDOW_CHROME_FRAME);
 assert(window_chrome_hit_at(chrome,417,150)==WINDOW_CHROME_FRAME);
 assert(window_chrome_hit_at(chrome,301,286)==WINDOW_CHROME_FLOAT);
 assert(window_chrome_hit_at(chrome,327,286)==WINDOW_CHROME_MINIMIZE);
 assert(window_chrome_hit_at(chrome,353,286)==WINDOW_CHROME_MAXIMIZE);
 assert(window_chrome_hit_at(chrome,379,286)==WINDOW_CHROME_CLOSE);
 assert(window_chrome_hit_at(chrome,408,290)==WINDOW_CHROME_RESIZE);
 assert(window_chrome_hit_at(chrome,418,278)==WINDOW_CHROME_RESIZE);
 assert(window_chrome_hit_at(chrome,1,1)==WINDOW_CHROME_NONE);
 assert(window_chrome_hit_at(chrome,200,150)==WINDOW_CHROME_NONE);
 assert(window_chrome_hit_at(chrome,WINDOW_CHROME_EDGE,WINDOW_CHROME_EDGE)==WINDOW_CHROME_NONE);
 struct wlr_box clip={0,0,220,300};
 window_chrome_clip(chrome,&clip);
 assert(window_chrome_hit_at(chrome,3,150)==WINDOW_CHROME_FRAME);
 assert(window_chrome_hit_at(chrome,417,150)==WINDOW_CHROME_NONE);
 window_chrome_clip(chrome,NULL);
 // The key tab rises out of the lower edge and never takes the pointer.
 struct wlr_scene_buffer *tab=chrome->strips[KEYS].scene;
 assert(!tab->node.enabled);
 window_chrome_keys(chrome,"Meta + Q Close|Meta + P Pin",.5);
 assert(tab->node.enabled && tab->dst_height==KEYS_H/2);
 assert(chrome->strips[KEYS].box.y==300-WINDOW_CHROME_BOTTOM-KEYS_H/2);
 double x=4,y=4;
 assert(!tab->point_accepts_input(tab,&x,&y));
 window_chrome_keys(chrome,"Meta + Q Close|Meta + P Pin",1);
 assert(tab->dst_height==KEYS_H);
 // A tab too wide for its frame drops whole keys from the end.
 const int two=chrome->keys.width;
 window_chrome_keys(chrome,"Meta + Q Close|Meta + P Pin|Meta + Shift + Arrows Rearrange-everything-here",1);
 assert(chrome->keys.width==two);
 window_chrome_keys(chrome,NULL,0);
 assert(!tab->node.enabled);
 window_chrome_destroy(chrome);
 wlr_scene_node_destroy(&scene->tree.node);
}

// The media deck deepens the lower edge; its controls hit inside the pocket and
// hiding it returns the edge to its plain depth.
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
  struct window_frame f=frame(600,400,"Player");
  f.scale=scales[i];
  window_chrome_update(chrome,&f);
  window_chrome_show(chrome,true);
  assert(chrome->strips[DECK].pixels_w==(int)ceil(301*scales[i]));
  // Pocket: x 159..460, y 358..390, between the name and the actions.
  assert(window_chrome_hit_at(chrome,390,373)==WINDOW_CHROME_MEDIA_PREVIOUS);
  assert(window_chrome_hit_at(chrome,416,373)==WINDOW_CHROME_MEDIA_TOGGLE);
  assert(window_chrome_hit_at(chrome,442,373)==WINDOW_CHROME_MEDIA_NEXT);
  assert(window_chrome_hit_at(chrome,300,387)==WINDOW_CHROME_MEDIA_SEEK);
  assert(window_chrome_hit_at(chrome,300,366)==WINDOW_CHROME_FRAME);
  assert(window_chrome_hit_at(chrome,80,376)==WINDOW_CHROME_TITLE);
  assert(window_chrome_hit_at(chrome,300,350)==WINDOW_CHROME_NONE);
  assert(window_chrome_hit_at(chrome,590,390)==WINDOW_CHROME_RESIZE);
  assert(window_chrome_media_seek(chrome,160)==0 && window_chrome_media_seek(chrome,478)==1);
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
  assert(window_chrome_media_contains(chrome,300,376) && !window_chrome_media_contains(chrome,80,376));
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
 assert(window_chrome_hit_at(chrome,390,373)==WINDOW_CHROME_FRAME);
 assert(window_chrome_hit_at(chrome,300,387)==WINDOW_CHROME_FRAME);
 assert(window_chrome_media_seek(chrome,300)<0);
 // A narrow frame keeps the play key.
 struct window_frame f=frame(200,400,"Player");
 window_chrome_update(chrome,&f);
 const struct wlr_box pocket=deck_box(chrome);
 assert(window_chrome_hit_at(chrome,pocket.x+pocket.width-18,376)==WINDOW_CHROME_MEDIA_TOGGLE);
 // Hiding the deck returns the lower edge to its plain depth.
 m.shown=false;
 window_chrome_media(chrome,&m);
 f=frame(600,400,"Player");
 window_chrome_update(chrome,&f);
 assert(chrome->strips[DECK].pixels_w==0);
 assert(window_chrome_hit_at(chrome,300,366)==WINDOW_CHROME_NONE);
 assert(window_chrome_hit_at(chrome,300,390)==WINDOW_CHROME_TITLE);
 window_chrome_destroy(chrome);
 wlr_scene_node_destroy(&scene->tree.node);
}

// Load scales and a note take room from the title, never from the actions, and
// a narrow frame drops them before it drops the name.
static void check_status(void) {
 struct wlr_scene *scene=wlr_scene_create();
 struct window_chrome *chrome=window_chrome_create(&scene->tree);
 assert(scene && chrome);
 const double scales[]={1,1.5,2};
 for(size_t i=0;i<sizeof scales/sizeof scales[0];i++) {
  struct window_frame f=frame(700,300,"Ghostty");
  f.scale=scales[i];f.title="task wm:test";
  window_chrome_update(chrome,&f);
  window_chrome_show(chrome,true);
  assert(!scales_layout(chrome).cpu.width && !scales_layout(chrome).ram.width);
  assert(!strcmp(chrome->title,"task wm:test") && !chrome->note);
  // Quiet scales come and go together, and leave the name and title 200 px.
  f.load=true;f.ram=1;
  window_chrome_update(chrome,&f);
  assert(scales_layout(chrome).cpu.width && scales_layout(chrome).ram.width);
  assert(name_room(chrome)>=QUIET_NAME);
  f.width=600;
  window_chrome_update(chrome,&f);
  assert(scales_layout(chrome).cpu.width && scales_layout(chrome).ram.width);
  f.width=500;
  window_chrome_update(chrome,&f);
  assert(!scales_layout(chrome).cpu.width && !scales_layout(chrome).ram.width);
  // There a high scale still shows, alone.
  f.cpu=5;f.cpu_high=true;
  window_chrome_update(chrome,&f);
  assert(scales_layout(chrome).cpu.width && !scales_layout(chrome).ram.width);
  f.width=700;f.ram=2;f.ram_high=true;
  window_chrome_update(chrome,&f);
  struct scales s=scales_layout(chrome);
  assert(s.cpu.width==SCALE_W && s.ram.width==SCALE_W && s.cpu.x+s.cpu.width<s.ram.x);
  assert(s.ram.x+s.ram.width<actions_left(chrome) && s.left==s.cpu.x);
  assert(window_chrome_hit_at(chrome,s.cpu.x+10,290)==WINDOW_CHROME_TITLE);
  // Room for one keeps the higher one.
  f.width=360;f.note="Claude needs you";
  window_chrome_update(chrome,&f);
  assert(!scales_layout(chrome).cpu.width && !scales_layout(chrome).ram.width);
  f.note=NULL;f.width=380;
  window_chrome_update(chrome,&f);
  s=scales_layout(chrome);
  assert(s.cpu.width && !s.ram.width);
  f.ram=8;
  window_chrome_update(chrome,&f);
  s=scales_layout(chrome);
  assert(!s.cpu.width && s.ram.width);
  // Beside a deck the scales stack and the pocket clears both ends.
  struct window_media m={.shown=true,.playing=true,.caps=15,.title="Track",.length_ms=300000};
  f.width=1000;f.note="Codex needs you";f.microphone=f.camera=true;
  window_chrome_media(chrome,&m);
  window_chrome_update(chrome,&f);
  s=scales_layout(chrome);
  assert(s.cpu.x==s.ram.x && s.cpu.y+s.cpu.height<s.ram.y);
  const struct wlr_box pocket=deck_box(chrome);
  assert(pocket.width>=300 && pocket.x+pocket.width<s.cpu.x);
  assert(pocket.x>chin_left(chrome)+NAME_ICON+NAME_GAP+name_room(chrome)+deck_note_room(chrome)+
   MIC_MARK_W+CAMERA_MARK_W);
  m.shown=false;
  window_chrome_media(chrome,&m);
 }
 window_chrome_destroy(chrome);
 wlr_scene_node_destroy(&scene->tree.node);
}

// The switch between the focused window and the total stands left of both
// scales and leaves together with them.
static void check_load_switch(void) {
 struct wlr_scene *scene=wlr_scene_create();
 struct window_chrome *chrome=window_chrome_create(&scene->tree);
 const struct window_frame_tab tabs[]={{.title="task wm:build"},{.title="nvim notes.md"},{.title="journalctl"}};
 for(int deck=0;deck<2;deck++) for(int n=0;n<=3;n+=3) for(int group=0;group<2;group++) {
  const struct window_media m={.shown=deck,.playing=true,.caps=15,.title="Track",.length_ms=300000};
  window_chrome_media(chrome,&m);
  window_chrome_show(chrome,true);
  int seen=0;
  for(int w=340;w<=2560;w+=20) {
   struct window_frame f=frame(w,300,"Ghostty");
   f.title="task wm:test";f.tabs=tabs;f.tab_count=n;f.group=group?1:0;f.small_actions=group;
   f.load=true;f.cpu=4;f.ram=2;
   window_chrome_update(chrome,&f);
   assert(!scales_layout(chrome).change.width);
   for(int total=0;total<2;total++) {
    f.load_switch=total?WINDOW_LOAD_TOTAL:WINDOW_LOAD_FOCUSED;
    window_chrome_update(chrome,&f);
    const struct scales s=scales_layout(chrome);
    assert(window_chrome_load_switch_fits(chrome,&f)==(s.change.width>0));
    assert(!s.change.width==!s.cpu.width && !s.cpu.width==!s.ram.width);
    if(!s.change.width) {assert(!seen);continue;}
    seen=w;
    assert(s.left==s.change.x && s.change.x+s.change.width<s.cpu.x);
    assert(s.change.y>=300-chrome_bottom(chrome) && s.change.y+s.change.height<=300);
    const double x=s.change.x+s.change.width*.5;
    assert(window_chrome_hit_at(chrome,x,285)==WINDOW_CHROME_LOAD_SWITCH);
    assert(window_chrome_hit_at(chrome,s.change.x+1,285)==WINDOW_CHROME_LOAD_SWITCH);
    assert(window_chrome_hit_at(chrome,s.cpu.x+4,285)==WINDOW_CHROME_TITLE);
    assert(window_chrome_hit_at(chrome,x,100)!=WINDOW_CHROME_LOAD_SWITCH);
    if(n) assert(tabs_layout(chrome).end<s.change.x);
    if(deck) assert(deck_box(chrome).x+deck_box(chrome).width<s.change.x && deck_box(chrome).width>=DECK_KEY);
   }
  }
  assert(seen);
  // A high scale alone needs no switch.
  struct window_frame f=frame(500,300,"Ghostty");
  f.load=f.cpu_high=true;f.cpu=5;f.load_switch=WINDOW_LOAD_TOTAL;
  if(!deck && !n && !group) {
   window_chrome_update(chrome,&f);
   const struct scales s=scales_layout(chrome);
   assert(s.cpu.width && !s.ram.width && !s.change.width);
  }
 }
 window_chrome_destroy(chrome);
 wlr_scene_node_destroy(&scene->tree.node);
}

// A sliding edge blends two layouts. Every step keeps its parts apart and inside
// the edge, starts and ends at the resting layouts and grows one way.
static void check_deck_slide(void) {
 struct wlr_scene *scene=wlr_scene_create();
 struct window_chrome *chrome=window_chrome_create(&scene->tree);
 assert(scene && chrome);
 window_chrome_show(chrome,true);
 const struct window_frame_tab tabs[]={{.title="Wayland docs"},{.title="Inbox",.attention=true},{.title="A rather long page title that has to be cut"}};
 int most=0;
 for(int n=0;n<=3;n+=n?1:2) for(int noted=0;noted<2;noted++) for(int w=170;w<=2300;w+=71) {
  struct window_frame f=frame(w,300,"Brave");
  f.scale=1.5;f.tabs=tabs;f.tab_count=n;f.tab_open=1;f.title="A page title";f.load=true;f.cpu=4;f.ram=2;
  f.load_switch=WINDOW_LOAD_FOCUSED;f.pinned=true;
  if(noted) f.note="Claude needs you";
  struct window_media m={.playing=true,.caps=15,.title="Track",.artist="Artist",.length_ms=300000};
  window_chrome_media(chrome,&m);
  window_chrome_update(chrome,&f);
  const struct tab_row plain=tabs_layout(chrome);
  const struct scales before=scales_layout(chrome);
  m.shown=true;
  window_chrome_media(chrome,&m);
  window_chrome_update(chrome,&f);
  const struct wlr_box rest=deck_box(chrome);
  const struct tab_row deck=tabs_layout(chrome);
  int depth=WINDOW_CHROME_BOTTOM,width=0;
  for(int step=0;step<=20;step++) {
   m.sunk=1-step/20.;
   window_chrome_media(chrome,&m);
   window_chrome_update(chrome,&f);
   const int bottom=chrome_bottom(chrome);
   assert(bottom>=depth && bottom<=WINDOW_CHROME_BOTTOM+WINDOW_MEDIA_DECK);
   assert(chrome->strips[BOTTOM].box.y==300-bottom && chrome->strips[BOTTOM].box.height==bottom);
   depth=bottom;
   const struct tab_row row=tabs_layout(chrome);
   const struct scales s=scales_layout(chrome);
   const struct wlr_box pocket=deck_box(chrome);
   for(int i=0;i<row.count;i++) {
    assert(row.box[i].y>=300-bottom && row.box[i].y+TAB_H<=300-LIGHT_BAR);
    assert(row.box[i].x>=chin_left(chrome) && row.box[i].x+row.box[i].width<=actions_left(chrome));
    if(i) assert(row.box[i].x>row.box[i-1].x+row.box[i-1].width);
    if(chrome->strips[DECK].pixels_w) assert(row.box[i].x+row.box[i].width<=pocket.x);
   }
   if(chrome->strips[DECK].pixels_w) {
    const struct wlr_scene_buffer *glass=chrome->strips[DECK].scene;
    assert(pocket.x+pocket.width<=rest.x+rest.width && pocket.width>=width);
    assert(pocket.x+pocket.width<s.left);
    assert(glass->node.y>300-bottom && glass->node.y+glass->dst_height<=300-LIGHT_BAR);
    width=pocket.width;
    most=width>most?width:most;
   }
   if(!step) {
    assert(!chrome->strips[DECK].pixels_w && s.left==before.left && row.count==(plain.count==deck.count?plain.count:deck.count));
    for(int i=0;i<row.count && plain.count==deck.count;i++) assert(row.box[i].x==plain.box[i].x && row.box[i].width==plain.box[i].width);
   }
  }
  const struct wlr_box end=deck_box(chrome);
  assert(depth==WINDOW_CHROME_BOTTOM+WINDOW_MEDIA_DECK && end.x==rest.x && end.y==rest.y && end.width==rest.width);
  // A leaving deck keeps its track but takes no press, and the plain edge is back.
  m=(struct window_media){.sunk=.2,.leaving=true};
  window_chrome_media(chrome,&m);
  window_chrome_update(chrome,&f);
  assert(chrome->media.shown && !strcmp(chrome->media.title,"Track"));
  const struct wlr_box gone=deck_box(chrome);
  if(gone.width) assert(window_chrome_hit_at(chrome,gone.x+gone.width-18,gone.y+15)<WINDOW_CHROME_MEDIA_TOGGLE);
  m=(struct window_media){.sunk=1};
  window_chrome_media(chrome,&m);
  window_chrome_update(chrome,&f);
  assert(chrome_bottom(chrome)==WINDOW_CHROME_BOTTOM && !chrome->strips[DECK].pixels_w);
 }
 assert(most==DECK_WIDEST);
 // One step on a wide frame, for the frame budget.
 struct window_frame f=frame(2560,1400,"Brave");
 f.scale=1.5;f.tabs=tabs;f.tab_count=3;f.load=true;
 struct window_media m={.shown=true,.playing=true,.caps=15,.title="Track",.artist="Artist",.length_ms=300000};
 const long long start=window_chrome_now_ms();
 for(int i=0;i<60;i++) {m.sunk=1-i/60.;window_chrome_media(chrome,&m);window_chrome_update(chrome,&f);}
 printf("deck slide step: %.2f ms\n",(window_chrome_now_ms()-start)/60.);
 window_chrome_destroy(chrome);
 wlr_scene_node_destroy(&scene->tree.node);
}

// Same-app tabs: plates follow the name, give way in order and never reach the
// actions, at any width, count and output scale.
static void check_tabs(void) {
 struct wlr_scene *scene=wlr_scene_create();
 struct window_chrome *chrome=window_chrome_create(&scene->tree);
 assert(scene && chrome);
 struct window_frame_tab tabs[WINDOW_TABS];
 for(int i=0;i<WINDOW_TABS;i++) tabs[i]=(struct window_frame_tab){i%2?"Inbox":"A rather long page title that has to be cut",i==3};
 const double scales[]={1,1.5,2};
 for(size_t s=0;s<3;s++) for(int deck=0;deck<2;deck++) for(int n=2;n<=WINDOW_TABS;n++) for(int w=170;w<=1500;w+=70) {
  struct window_media m={.shown=deck!=0,.playing=true,.caps=15,.title="Track",.length_ms=300000};
  window_chrome_media(chrome,&m);
  struct window_frame f=frame(w,300,"Brave");
  f.scale=scales[s];f.tabs=tabs;f.tab_count=n;f.tab_open=1;f.load=true;f.cpu=2;
  if(n%3==0) f.note="Claude needs you";
  window_chrome_update(chrome,&f);
  window_chrome_show(chrome,true);
  const struct tab_row row=tabs_layout(chrome);
  assert(row.count==n || row.count==1 || !row.count);
  const struct wlr_box pocket=deck_box(chrome);
  if(pocket.width) {
   const struct wlr_box key=deck_layout(&chrome->media,pocket.width).toggle;
   assert(pocket.width==DECK_KEY || pocket.width>=DECK_TITLED);
   assert(chrome->strips[DECK].pixels_w && key.x>=0 && key.x+key.width<=pocket.width);
   assert(window_chrome_hit_at(chrome,pocket.x+key.x+key.width*.5,pocket.y+key.y+key.height*.5)==WINDOW_CHROME_MEDIA_TOGGLE);
  }
  for(int i=0;i<row.count;i++) {
   const struct wlr_box b=row.box[i];
   assert(b.width>=TAB_SLIM && b.x>=chin_left(chrome));
   assert(b.x+b.width<=scales_layout(chrome).left);
   assert(!pocket.width || b.x+b.width<=pocket.x);
   if(i) assert(b.x>row.box[i-1].x+row.box[i-1].width);
   const double x=b.x+b.width*.5;
   assert(window_chrome_hit_at(chrome,x,290)==WINDOW_CHROME_TAB);
   assert(window_chrome_tab_at(chrome,x,290)==(row.count==1?2%n:i));
   assert(window_chrome_tab_at(chrome,x,100)<0);
   // Every titled plate has the same width and ends in its own Close.
   const bool titled=tab_titled(chrome,&row,i);
   assert(b.width<=TAB_FIXED && (row.numbers || b.width==row.box[0].width));
   assert(!window_chrome_tab_close_at(chrome,b.x+4,290));
   assert(window_chrome_tab_close_at(chrome,b.x+b.width-6,290)==titled);
  }
  assert(window_chrome_hit_at(chrome,control(chrome,3).x+5,290)==WINDOW_CHROME_CLOSE);
  if(!deck && w>=940 && n==2) assert(row.name && !row.numbers && row.box[1].width==TAB_FIXED && scales_layout(chrome).cpu.width);
 }
 struct window_media m={0};
 window_chrome_media(chrome,&m);
 // Scales follow the number of tabs, never the length of a title.
 struct window_frame f=frame(760,300,"Brave");
 f.tabs=tabs;f.tab_count=2;f.load=true;
 window_chrome_update(chrome,&f);
 const int left=scales_layout(chrome).left;
 tabs[0].title="B";
 window_chrome_update(chrome,&f);
 assert(!strcmp(chrome->tabs[0].title,"B") && scales_layout(chrome).left==left);
 // One window is an ordinary frame.
 f.tab_count=1;
 window_chrome_update(chrome,&f);
 assert(!chrome->look.tab_count && window_chrome_hit_at(chrome,100,290)==WINDOW_CHROME_TITLE);
 struct wlr_scene_buffer *badge=wlr_scene_buffer_create(&scene->tree,NULL);
 assert(window_chrome_count_tile(badge,1.5,8) && badge->dst_width==WINDOW_TAB_COUNT_W);
 window_chrome_destroy(chrome);
 wlr_scene_node_destroy(&scene->tree.node);
}

// Hinting makes text up to a pixel wider at a fractional scale. A name with
// room is never cut there.
static void check_name_width(void) {
 assert(window_chrome_add_font("internal/shellfonts/fonts/chakra-petch/ChakraPetch-SemiBold.ttf"));
 shell_fonts("Chakra Petch","Sans");
 struct wlr_scene *scene=wlr_scene_create();
 struct window_chrome *chrome=window_chrome_create(&scene->tree);
 const struct window_frame_tab tabs[]={{.title="Inbox"},{.title="Calendar"}};
 const char *names[]={"Brave","Ghostty","Files","Zed","Slack"};
 for(int step=0;step<=8;step++) for(size_t i=0;i<sizeof names/sizeof names[0];i++) {
  struct window_frame f=frame(1200,300,names[i]);
  f.scale=1+step*.125;f.tabs=tabs;f.tab_count=2;
  window_chrome_update(chrome,&f);
  const int room=tabs_layout(chrome).name;
  assert(room>0 && room<TAB_NAME);
  cairo_surface_t *image=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,1,1);
  cairo_t *cr=cairo_create(image);
  cairo_scale(cr,f.scale,f.scale);
  PangoLayout *layout=text_layout(cr,CHIN_TEXT,true);
  pango_layout_set_width(layout,room*PANGO_SCALE);
  pango_layout_set_ellipsize(layout,PANGO_ELLIPSIZE_END);
  pango_layout_set_text(layout,names[i],-1);
  assert(!pango_layout_is_ellipsized(layout));
  g_object_unref(layout);
  cairo_destroy(cr);
  cairo_surface_destroy(image);
 }
 window_chrome_destroy(chrome);
 wlr_scene_node_destroy(&scene->tree.node);
 window_chrome_clear_fonts();
 shell_fonts("Sans","Sans");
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
 const uint32_t light=0xff000000u|shell.focus_metal;
 for(int scale=1;scale<=2;scale++) {
  double tones[2];
  for(int focused=0;focused<2;focused++) {
   struct window_chrome c={.w=scale==1?360:1440,.h=720,.scale=scale,.name="Atlas",
    .look={.minimize=true,.focused=focused,.lit=focused}};
   struct chrome_pixels *low=draw_strip(&c,(struct wlr_box){0,c.h-WINDOW_CHROME_BOTTOM,c.w,WINDOW_CHROME_BOTTOM},BOTTOM);
   struct chrome_pixels *top=draw_strip(&c,(struct wlr_box){0,0,c.w,WINDOW_CHROME_EDGE},TOP);
   assert(low && top);
   // The light runs along the bottom edge of the focused window only.
   assert((sample(low,c.w/2,WINDOW_CHROME_BOTTOM-1.5,scale)==light)==(focused!=0));
   assert(sample(low,c.w/2,WINDOW_CHROME_BOTTOM-LIGHT_BAR-1,scale)!=light);
   assert(sample(low,CUT-1,WINDOW_CHROME_BOTTOM-1.5,scale)!=light);
   tones[focused]=tone(sample(low,c.w/2,10,scale));
   // Dark well shows at the opening's edge, under any rounded app corner.
   assert(tone(sample(top,c.w/2,WINDOW_CHROME_EDGE-.5,scale))<.2);
   // The hull's cut is drawn, not scaled: equal runs on both axes at every
   // output scale, mirrored on both corners.
   for(int side=0;side<2;side++) {
    assert(alpha_at(top,2,4,scale,side)==0 && alpha_at(top,4,2,scale,side)==0);
    assert(alpha_at(top,6,5.5,scale,side)==255 && alpha_at(low,6,WINDOW_CHROME_BOTTOM-5.5,scale,side)==255);
   }
   wlr_buffer_drop(&low->buffer);
   wlr_buffer_drop(&top->buffer);
  }
  assert(tones[1]>tones[0]);
 }
 check_group_member();
 check_chrome_hit();
 check_media_deck();
 check_status();
 check_load_switch();
 check_tabs();
 check_deck_slide();
 check_name_width();
 puts("Verified the display frame at 1x and 2x, group, action and key tab bounds, and media deck hits at 1x, 1.5x and 2x.");
}
