// Exercise the production retained strip rasterizer without a display.
#include "../window-chrome.c"
#include <assert.h>
#include <stdio.h>

static uint32_t sample(struct chrome_pixels *strip, int x, int y) {
 cairo_surface_t *s=strip->image;
 unsigned char *row=cairo_image_surface_get_data(s)+y*cairo_image_surface_get_stride(s);
 return ((uint32_t *)row)[x];
}

int main(int argc, char **argv) {
 if(argc!=5) return 2;
 shell.machined=true;
 shell.active_header=strtoul(argv[1],NULL,16);
 shell.header=strtoul(argv[2],NULL,16);
 shell.member_edge=strtoul(argv[3],NULL,16);
 shell.well=strtoul(argv[4],NULL,16);
 shell_fonts("Sans","Sans");
 shell_load_materials("themes/atlas/assets/frame.png","themes/atlas/assets/key.png");
 assert(shell.header!=shell.active_header && shell.member_edge!=shell.well);
 for(int focused=0;focused<2;focused++) {
  for(int scale=1;scale<=2;scale++) {
   struct window_chrome c={.w=scale==1?360:1440,.h=720,.scale=scale,
    .small_actions=true,.focused=focused,.title="Atlas",.hints="Win+Q Close"};
   struct wlr_box top={0,0,c.w,WINDOW_CHROME_TOP};
   struct chrome_pixels *strip=draw_strip(&c,top,TOP);
   assert(strip);
   uint32_t expected=focused?shell.active_header:shell.header;
   assert(sample(strip,c.w/2*scale,20*scale)==(0xff000000u|expected));
   wlr_buffer_drop(&strip->buffer);
  }
 }
 puts("Verified native active and inactive member headers at 1x and 2x.");
}
