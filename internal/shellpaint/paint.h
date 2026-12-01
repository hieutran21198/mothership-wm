#ifndef MOTHERSHIP_THEME_PAINT_H
#define MOTHERSHIP_THEME_PAINT_H
#include <cairo.h>
#include <stdbool.h>
struct shell_palette {
  unsigned metal, metal_ink, well, glass, text, edge, member_edge, header,
      header_ink, active_header, active_ink, focus, accent;
  bool machined;
};
extern struct shell_palette shell;
static inline void shell_ink(cairo_t *cr, unsigned rgb, double alpha) {
  cairo_set_source_rgba(cr, ((rgb >> 16) & 255) / 255.,
                        ((rgb >> 8) & 255) / 255., (rgb & 255) / 255., alpha);
}
static inline void shell_stop(cairo_pattern_t *pattern, double offset,
                              unsigned rgb, double alpha) {
  cairo_pattern_add_color_stop_rgba(pattern, offset, ((rgb >> 16) & 255) / 255.,
                                    ((rgb >> 8) & 255) / 255.,
                                    (rgb & 255) / 255., alpha);
}
extern const char *shell_ui_font, *shell_display_font;
void shell_fonts(const char *ui, const char *display);
void shell_load_materials(const char *frame, const char *key);
bool shell_frame_material(cairo_t *cr, int width, int height, int top, int edge,
                          int foot);
bool shell_key_material(cairo_t *cr, double x, double y, double width,
                        double height);
#endif
