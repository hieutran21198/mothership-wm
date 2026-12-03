#ifndef MOTHERSHIP_THEME_PAINT_H
#define MOTHERSHIP_THEME_PAINT_H
#include <cairo.h>
#include <stdbool.h>
struct shell_palette {
  unsigned metal, metal_ink, well, glass, text, edge, member_edge, header,
      header_ink, active_header, active_ink, focus, accent, primary,
      focus_metal, ok, warn, danger, link, ice;
  // Machined is the drawn metal finish; fasteners and grain are its details.
  bool machined, fasteners, grain;
};
extern struct shell_palette shell;
extern unsigned shell_generation;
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
// A palette role as float components, for renderer colour initialisers.
#define SHELL_RGBA_F(rgb, alpha)                                               \
  {(((rgb) >> 16) & 255) / 255.f, (((rgb) >> 8) & 255) / 255.f,                \
   ((rgb) & 255) / 255.f, (alpha)}
// Scene rectangles with opacity use premultiplied color.
static inline void shell_premultiplied_rgba(float out[4], unsigned rgb, float alpha) {
  out[0] = (((rgb) >> 16) & 255) * alpha / 255.f;
  out[1] = (((rgb) >> 8) & 255) * alpha / 255.f;
  out[2] = ((rgb) & 255) * alpha / 255.f;
  out[3] = alpha;
}
extern const char *shell_ui_font, *shell_display_font;
void shell_fonts(const char *ui, const char *display);

enum { SHELL_WHITE = 0xffffff, SHELL_BLACK = 0 }; // theme-lint: allow neutral mix targets

// Machined finish. Everything below is drawn from the palette and the caller's
// geometry in logical pixels, so it stays exact at any size and output scale.
struct shell_point {
  double x, y;
};
unsigned shell_mix(unsigned a, unsigned b, double t);
// Lettering on a primary key.
unsigned shell_primary_ink(void);
void shell_octagon(struct shell_point p[8], double x, double y, double w,
                   double h, double cut);
void shell_box(struct shell_point p[4], double x, double y, double w, double h);
// A new path along a clockwise contour, moved inward by inset along each edge
// normal. Negative moves outward. Diagonals keep their angle.
void shell_contour(cairo_t *cr, const struct shell_point *p, int n,
                   double inset);
// The band between two insets of a contour. Each face is toned by how it meets
// the light; recess inverts that for the walls of an opening.
void shell_bevel(cairo_t *cr, const struct shell_point *p, int n, double a,
                 double b, unsigned base, bool recess, double hi, double lo);
enum { SHELL_SHADOW = 1, SHELL_FLAT = 2, SHELL_NO_GRAIN = 4 };
// A machined plate. With an inner contour it is a frame around an opening whose
// walls drop by inner_bevel.
void shell_metal(cairo_t *cr, const struct shell_point *outer, int n,
                 const struct shell_point *inner, int m, unsigned base,
                 double inner_bevel, unsigned flags);
// Center of the flat face between corresponding edges of a machined frame.
struct shell_point shell_metal_face_center(const struct shell_point *outer,
    const struct shell_point *inner, int n, int edge, double inner_bevel);
void shell_inner_shadow(cairo_t *cr, const struct shell_point *p, int n,
                        double reach, double strength);
// A display or sheet set into the metal. A collar is cut around it on request.
void shell_well(cairo_t *cr, const struct shell_point *p, int n, unsigned fill,
                bool flat, bool collar);
enum {
  SHELL_KEY_HOVER = 1,
  SHELL_KEY_DOWN = 2,
  SHELL_KEY_ON = 4,
  SHELL_KEY_OFF = 8,
  SHELL_KEY_FOCUS = 16,
  SHELL_KEY_PRIMARY = 32,
};
// A raised key in a fixed outer box. Returns the ink for its glyph or label.
unsigned shell_key(cairo_t *cr, double x, double y, double w, double h,
                   double cut, unsigned state);
// Draw the same face during a press or release, with travel from 0 to 1.
unsigned shell_key_with_travel(cairo_t *cr, double x, double y, double w,
                              double h, double cut, unsigned state, double travel);
void shell_keycap(cairo_t *cr, double x, double y, double w, double h);
void shell_fastener(cairo_t *cr, double x, double y, double r, bool bore);
void shell_groove(cairo_t *cr, double x, double y, double w);
#endif
