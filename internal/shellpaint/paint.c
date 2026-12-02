// go:build linux && cgo && (panel || wlroots)
#include "paint.h"
#include <glib.h>
#include <math.h>
#include <stddef.h>
const char *shell_ui_font, *shell_display_font;
void shell_fonts(const char *ui, const char *display) {
  g_free((char *)shell_ui_font);
  g_free((char *)shell_display_font);
  shell_ui_font = g_strdup(ui);
  shell_display_font = g_strdup(display);
}
struct shell_palette shell;
unsigned shell_generation;

enum { WHITE = SHELL_WHITE, BLACK = SHELL_BLACK };
enum { METAL_BEVEL=2, METAL_LIP=2, METAL_OPENING_GAP=1 };
// Toward the light, in screen coordinates: above and a little to the left.
static const double light_x = -.5, light_y = -.866;

unsigned shell_mix(unsigned a, unsigned b, double t) {
  unsigned out = 0;
  for (unsigned shift = 0; shift < 24; shift += 8) {
    double from = (a >> shift) & 255, to = (b >> shift) & 255;
    out |= (unsigned)lround(from + (to - from) * t) << shift;
  }
  return out;
}
unsigned shell_primary_ink(void) { return shell_mix(shell.text, WHITE, .5); }

void shell_octagon(struct shell_point p[8], double x, double y, double w,
                   double h, double c) {
  const struct shell_point o[8] = {
      {x + c, y},         {x + w - c, y},     {x + w, y + c}, {x + w, y + h - c},
      {x + w - c, y + h}, {x + c, y + h},     {x, y + h - c}, {x, y + c}};
  for (int i = 0; i < 8; i++)
    p[i] = o[i];
}
void shell_box(struct shell_point p[4], double x, double y, double w,
               double h) {
  p[0] = (struct shell_point){x, y};
  p[1] = (struct shell_point){x + w, y};
  p[2] = (struct shell_point){x + w, y + h};
  p[3] = (struct shell_point){x, y + h};
}

// Each offset vertex is the intersection of its two displaced edge lines.
static struct shell_point offset(const struct shell_point *p, int n, int i,
                                 double d) {
  struct shell_point a = p[(i + n - 1) % n], b = p[i], c = p[(i + 1) % n];
  double al = hypot(b.x - a.x, b.y - a.y), bl = hypot(c.x - b.x, c.y - b.y);
  double ux = -(b.y - a.y) / al, uy = (b.x - a.x) / al;
  double vx = -(c.y - b.y) / bl, vy = (c.x - b.x) / bl;
  double k = 1 + ux * vx + uy * vy;
  return (struct shell_point){b.x + d * (ux + vx) / k, b.y + d * (uy + vy) / k};
}

struct shell_point shell_metal_face_center(const struct shell_point *outer,
    const struct shell_point *inner, int n, int edge, double inner_bevel) {
  int next = (edge + 1) % n;
  double rim = METAL_BEVEL + METAL_LIP;
  double opening = -(inner_bevel + METAL_OPENING_GAP);
  struct shell_point a = offset(outer, n, edge, rim);
  struct shell_point b = offset(outer, n, next, rim);
  struct shell_point c = offset(inner, n, edge, opening);
  struct shell_point d = offset(inner, n, next, opening);
  return (struct shell_point){(a.x + b.x + c.x + d.x) / 4,
                              (a.y + b.y + c.y + d.y) / 4};
}
static void add_contour(cairo_t *cr, const struct shell_point *p, int n,
                        double inset) {
  for (int i = 0; i < n; i++) {
    struct shell_point q = offset(p, n, i, inset);
    if (i)
      cairo_line_to(cr, q.x, q.y);
    else
      cairo_move_to(cr, q.x, q.y);
  }
  cairo_close_path(cr);
}
void shell_contour(cairo_t *cr, const struct shell_point *p, int n,
                   double inset) {
  cairo_new_path(cr);
  add_contour(cr, p, n, inset);
}

// How squarely the outward face of edge i meets the light, -1 to 1.
static double facing(const struct shell_point *p, int n, int i) {
  struct shell_point a = p[i], b = p[(i + 1) % n];
  double dx = b.x - a.x, dy = b.y - a.y, len = hypot(dx, dy);
  return len > 0 ? (dy * light_x - dx * light_y) / len : 0;
}
void shell_bevel(cairo_t *cr, const struct shell_point *p, int n, double a,
                 double b, unsigned base, bool recess, double hi, double lo) {
  cairo_save(cr);
  // Adjoining faces share an edge exactly; antialiasing would open a seam.
  cairo_set_antialias(cr, CAIRO_ANTIALIAS_NONE);
  for (int i = 0; i < n; i++) {
    int j = (i + 1) % n;
    struct shell_point o0 = offset(p, n, i, a), o1 = offset(p, n, j, a);
    struct shell_point i0 = offset(p, n, i, b), i1 = offset(p, n, j, b);
    double lit = facing(p, n, i) * (recess ? -1 : 1);
    cairo_new_path(cr);
    cairo_move_to(cr, o0.x, o0.y);
    cairo_line_to(cr, o1.x, o1.y);
    cairo_line_to(cr, i1.x, i1.y);
    cairo_line_to(cr, i0.x, i0.y);
    cairo_close_path(cr);
    shell_ink(cr,
              lit >= 0 ? shell_mix(base, WHITE, hi * lit)
                       : shell_mix(base, BLACK, lo * -lit),
              1);
    cairo_fill(cr);
  }
  cairo_restore(cr);
}

static void bounds(const struct shell_point *p, int n, double *x, double *y,
                   double *w, double *h) {
  double x0 = p[0].x, y0 = p[0].y, x1 = x0, y1 = y0;
  for (int i = 1; i < n; i++) {
    x0 = fmin(x0, p[i].x);
    y0 = fmin(y0, p[i].y);
    x1 = fmax(x1, p[i].x);
    y1 = fmax(y1, p[i].y);
  }
  *x = x0;
  *y = y0;
  *w = x1 - x0;
  *h = y1 - y0;
}
// A gradient across a box at a CSS-style angle: 180 runs top to bottom.
static cairo_pattern_t *sheen(double x, double y, double w, double h,
                              double degrees) {
  double a = degrees * G_PI / 180, dx = sin(a), dy = -cos(a);
  double reach = (fabs(w * dx) + fabs(h * dy)) / 2;
  double cx = x + w / 2, cy = y + h / 2;
  return cairo_pattern_create_linear(cx - dx * reach, cy - dy * reach,
                                     cx + dx * reach, cy + dy * reach);
}
static double hash(double n) {
  double s = sin(n * 127.1 + 311.7) * 43758.5453;
  return s - floor(s);
}
// Brushed lines: a faint regular pitch and irregular streaks, built once.
static cairo_pattern_t *brush(void) {
  static cairo_pattern_t *pattern;
  if (pattern)
    return pattern;
  enum { W = 512, H = 96 };
  cairo_surface_t *tile = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, W, H);
  cairo_t *cr = cairo_create(tile);
  for (int y = 0; y < H; y++) {
    if (y % 3 == 0) {
      cairo_set_source_rgba(cr, 1, 1, 1, .06);
      cairo_rectangle(cr, 0, y, W, 1);
      cairo_fill(cr);
    }
    double x = -hash(y) * 140;
    for (int i = 0; x < W; i++) {
      double len = 60 + hash(y * 3.1 + i * 7.7) * 260;
      double a = (hash(y * 1.7 + i * 13.3) - .5) * .05;
      if (a > 0)
        cairo_set_source_rgba(cr, 1, 1, 1, a);
      else
        cairo_set_source_rgba(cr, 0, 0, 0, -a);
      cairo_rectangle(cr, x, y, len, 1);
      cairo_fill(cr);
      x += len;
    }
  }
  cairo_destroy(cr);
  pattern = cairo_pattern_create_for_surface(tile);
  cairo_surface_destroy(tile);
  cairo_pattern_set_extend(pattern, CAIRO_EXTEND_REPEAT);
  cairo_pattern_set_filter(pattern, CAIRO_FILTER_NEAREST);
  return pattern;
}

void shell_metal(cairo_t *cr, const struct shell_point *outer, int n,
                 const struct shell_point *inner, int m, unsigned base,
                 double inner_bevel, unsigned flags) {
  double x, y, w, h;
  bounds(outer, n, &x, &y, &w, &h);
  const double edge = METAL_BEVEL;
  cairo_save(cr);
  cairo_set_fill_rule(cr, CAIRO_FILL_RULE_EVEN_ODD);
  if (flags & SHELL_SHADOW) {
    // Contact shadow from stacked contours: no blur pass, exact at any scale.
    // It falls outside the plate only; an opening keeps its own inner shadow.
    cairo_set_source_rgba(cr, 0, 0, 0, .045);
    for (int i = 6; i >= 1; i--) {
      cairo_save(cr);
      cairo_translate(cr, 1, 2.6);
      shell_contour(cr, outer, n, -i * .75);
      cairo_restore(cr);
      if (inner)
        add_contour(cr, inner, m, 0);
      cairo_fill(cr);
    }
  }
  shell_contour(cr, outer, n, 0);
  if (inner)
    add_contour(cr, inner, m, 0);
  shell_ink(cr, shell_mix(base, BLACK, .5), 1);
  cairo_fill(cr);
  shell_bevel(cr, outer, n, 0, edge, shell_mix(base, BLACK, .22), false, .6, .6);

  shell_contour(cr, outer, n, edge);
  if (inner)
    add_contour(cr, inner, m, -METAL_OPENING_GAP);
  cairo_pattern_t *face;
  if (flags & SHELL_FLAT) {
    face = sheen(x, y, w, h, 180);
    shell_stop(face, 0, shell_mix(base, WHITE, .13), 1);
    shell_stop(face, 1, shell_mix(base, BLACK, .06), 1);
  } else {
    // Lathe sheen: light, mid, light again, then the shaded lower corner.
    face = sheen(x, y, w, h, 153);
    shell_stop(face, 0, shell_mix(base, WHITE, .55), 1);
    shell_stop(face, .27, base, 1);
    shell_stop(face, .52, shell_mix(base, WHITE, .24), 1);
    shell_stop(face, .76, shell_mix(base, BLACK, .11), 1);
    shell_stop(face, 1, shell_mix(base, BLACK, .04), 1);
  }
  cairo_set_source(cr, face);
  cairo_pattern_destroy(face);
  if ((flags & SHELL_NO_GRAIN) || !shell.grain) {
    cairo_fill(cr);
  } else {
    cairo_fill_preserve(cr);
    cairo_set_source(cr, brush());
    cairo_fill(cr);
  }
  // Light top edge and dark lower lip, on one band inside the edge.
  shell_bevel(cr, outer, n, edge, edge + METAL_LIP, base, false, .86, .34);
  if (inner)
    shell_bevel(cr, inner, m, -(inner_bevel + METAL_OPENING_GAP),
                -METAL_OPENING_GAP, base, true, .7, .5);
  cairo_restore(cr);
}

void shell_inner_shadow(cairo_t *cr, const struct shell_point *p, int n,
                        double reach, double strength) {
  cairo_save(cr);
  shell_contour(cr, p, n, 0);
  cairo_clip(cr);
  for (int i = 0; i < n; i++) {
    struct shell_point a = p[i], b = p[(i + 1) % n];
    double dx = b.x - a.x, dy = b.y - a.y, len = hypot(dx, dy);
    if (len <= 0)
      continue;
    // Walls that face away from the light cast further into the opening.
    double s = strength * (.25 + .75 * fmax(0, facing(p, n, i)));
    double nx = -dy / len * reach, ny = dx / len * reach;
    cairo_pattern_t *fall =
        cairo_pattern_create_linear(a.x, a.y, a.x + nx, a.y + ny);
    cairo_pattern_add_color_stop_rgba(fall, 0, 0, 0, 0, s);
    cairo_pattern_add_color_stop_rgba(fall, 1, 0, 0, 0, 0);
    // Neighbouring bands meet on the corner's mitre, so no wedge is left unshaded.
    struct shell_point ia = offset(p, n, i, reach),
                       ib = offset(p, n, (i + 1) % n, reach);
    cairo_new_path(cr);
    cairo_move_to(cr, a.x, a.y);
    cairo_line_to(cr, b.x, b.y);
    cairo_line_to(cr, ib.x, ib.y);
    cairo_line_to(cr, ia.x, ia.y);
    cairo_close_path(cr);
    cairo_set_source(cr, fall);
    cairo_fill(cr);
    cairo_pattern_destroy(fall);
  }
  cairo_restore(cr);
}

void shell_well(cairo_t *cr, const struct shell_point *p, int n, unsigned fill,
                bool flat, bool collar) {
  double x, y, w, h;
  bounds(p, n, &x, &y, &w, &h);
  cairo_save(cr);
  if (collar)
    shell_bevel(cr, p, n, -2.4, 0, shell.metal, true, .78, .55);
  shell_contour(cr, p, n, 0);
  if (flat) {
    shell_ink(cr, fill, 1);
  } else {
    cairo_pattern_t *floor = sheen(x, y, w, h, 155);
    shell_stop(floor, 0, shell_mix(fill, WHITE, .07), 1);
    shell_stop(floor, 1, shell_mix(fill, BLACK, .38), 1);
    cairo_set_source(cr, floor);
    cairo_pattern_destroy(floor);
  }
  cairo_fill(cr);
  shell_inner_shadow(cr, p, n, 6, flat ? .22 : .5);
  shell_contour(cr, p, n, .5);
  shell_ink(cr, shell_mix(fill, BLACK, flat ? .42 : .6), 1);
  cairo_set_line_width(cr, 1);
  cairo_stroke(cr);
  cairo_restore(cr);
}

unsigned shell_key(cairo_t *cr, double x, double y, double w, double h,
                   double cut, unsigned state) {
  return shell_key_with_travel(cr, x, y, w, h, cut, state,
                               (state & SHELL_KEY_DOWN) != 0);
}

unsigned shell_key_with_travel(cairo_t *cr, double x, double y, double w,
                              double h, double cut, unsigned state, double travel) {
  const unsigned m = shell.metal;
  bool off = state & SHELL_KEY_OFF, on = !off && (state & SHELL_KEY_ON);
  bool hover = !off && (state & SHELL_KEY_HOVER);
  bool primary = !off && (state & SHELL_KEY_PRIMARY);
  double press = off ? 0 : travel;
  double depth = on ? 1 : press;
  // top, middle and bottom of the cap, its border, lower lip and inner ring
  unsigned top, mid, low, border, lip, ring, ink = shell.metal_ink;
  if (off) {
    top = shell_mix(m, BLACK, .04);
    mid = shell_mix(m, BLACK, .05);
    low = shell_mix(m, BLACK, .07);
    border = lip = shell_mix(m, BLACK, .22);
    ring = shell_mix(m, WHITE, .14);
    ink = shell_mix(m, BLACK, .32);
  } else if (on) {
    top = shell_mix(shell.well, m, .12);
    mid = shell_mix(shell.well, m, .07);
    low = shell_mix(shell.well, m, .02);
    border = shell.accent;
    lip = shell_mix(shell.accent, BLACK, .45);
    ring = shell_mix(shell.well, BLACK, .45);
    ink = shell.accent;
  } else if (primary) {
    top = shell_mix(shell.primary, WHITE, hover ? .26 : .16);
    mid = shell.primary;
    low = shell_mix(shell.primary, BLACK, .16);
    border = shell_mix(shell.primary, BLACK, .42);
    lip = shell_mix(shell.primary, BLACK, .64);
    ring = shell_mix(shell.primary, WHITE, .32);
    ink = shell_primary_ink();
  } else {
    top = shell_mix(m, WHITE, hover ? .95 : .74);
    mid = shell_mix(m, WHITE, hover ? .24 : .02);
    low = shell_mix(m, BLACK, hover ? .05 : .13);
    border = shell_mix(m, BLACK, hover ? .52 : .44);
    lip = shell_mix(m, BLACK, .6);
    ring = shell_mix(m, WHITE, .55);
  }
  if (press > 0 && !on) {
    top = shell_mix(top, BLACK, .17 * press);
    mid = shell_mix(mid, BLACK, .17 * press);
    low = shell_mix(low, BLACK, .17 * press);
  }
  const double lip_h = off ? 1 : 3 - 2 * depth, dy = depth;
  struct shell_point box[8], cap[8];
  shell_octagon(box, x, y, w, h, cut);
  cairo_save(cr);
  if (!off) {
    // The pocket's lower edge catches light under the key.
    cairo_translate(cr, 0, 1);
    shell_contour(cr, box, 8, 0);
    cairo_set_source_rgba(cr, 1, 1, 1, .55);
    cairo_fill(cr);
    cairo_translate(cr, 0, -1);
  }
  shell_contour(cr, box, 8, 0);
  shell_ink(cr, border, 1);
  cairo_fill_preserve(cr);
  cairo_save(cr);
  cairo_clip(cr);
  cairo_rectangle(cr, x, y + h - lip_h - 1, w, lip_h + 1);
  shell_ink(cr, lip, 1);
  cairo_fill(cr);
  cairo_restore(cr);
  shell_octagon(cap, x + 1, y + 1 + dy, w - 2, h - 1 - lip_h - dy,
                fmax(1, cut - .6));
  shell_contour(cr, cap, 8, 0);
  cairo_pattern_t *face = sheen(x + 1, y + 1 + dy, w - 2, h - 1 - lip_h - dy, 160);
  shell_stop(face, 0, top, 1);
  shell_stop(face, .65, mid, 1);
  shell_stop(face, 1, low, 1);
  cairo_set_source(cr, face);
  cairo_pattern_destroy(face);
  cairo_fill(cr);
  shell_contour(cr, cap, 8, .5);
  shell_ink(cr, ring, 1);
  cairo_set_line_width(cr, 1);
  cairo_stroke(cr);
  if (depth > 0)
    shell_inner_shadow(cr, cap, 8, 4, .45 * depth);
  if (state & SHELL_KEY_FOCUS) {
    // Inside the cap, so it survives a widget that clips to its own box.
    shell_contour(cr, cap, 8, 2.75);
    shell_ink(cr, on ? shell.focus : primary ? shell_primary_ink() : shell.focus_metal, 1);
    cairo_set_line_width(cr, 1.5);
    cairo_stroke(cr);
  }
  cairo_restore(cr);
  return ink;
}

void shell_keycap(cairo_t *cr, double x, double y, double w, double h) {
  struct shell_point box[8], cap[8];
  shell_octagon(box, x, y, w, h, 3);
  shell_octagon(cap, x + .5, y + .5, w - 1, h - 2.5, 2.5);
  cairo_save(cr);
  shell_contour(cr, box, 8, 0);
  shell_ink(cr, shell_mix(shell.metal, BLACK, .5), 1);
  cairo_fill(cr);
  shell_contour(cr, cap, 8, 0);
  cairo_pattern_t *face = sheen(x, y, w, h - 2, 180);
  shell_stop(face, 0, shell_mix(shell.metal, WHITE, .45), 1);
  shell_stop(face, 1, shell_mix(shell.metal, BLACK, .14), 1);
  cairo_set_source(cr, face);
  cairo_pattern_destroy(face);
  cairo_fill(cr);
  cairo_restore(cr);
}

void shell_fastener(cairo_t *cr, double x, double y, double r, bool bore) {
  if (!shell.fasteners)
    return;
  const unsigned m = shell.metal;
  cairo_save(cr);
  cairo_new_path(cr);
  if (bore) {
    // Counterbore: the far wall is lit, the near wall is in shadow.
    cairo_pattern_t *wall = sheen(x - r - 3, y - r - 3, 2 * r + 6, 2 * r + 6, 150);
    shell_stop(wall, 0, shell_mix(m, BLACK, .5), 1);
    shell_stop(wall, 1, shell_mix(m, WHITE, .7), 1);
    cairo_arc(cr, x, y, r + 3, 0, 2 * G_PI);
    cairo_set_source(cr, wall);
    cairo_pattern_destroy(wall);
    cairo_fill(cr);
    cairo_arc(cr, x, y, r + 1.8, 0, 2 * G_PI);
    shell_ink(cr, shell_mix(m, BLACK, .34), 1);
    cairo_fill(cr);
  } else {
    cairo_arc(cr, x, y + 1, r, 0, 2 * G_PI);
    shell_ink(cr, shell_mix(m, WHITE, .75), 1);
    cairo_fill(cr);
  }
  cairo_arc(cr, x, y, r, 0, 2 * G_PI);
  shell_ink(cr, shell_mix(m, BLACK, .44), 1);
  cairo_fill(cr);
  // Slotted head: one diagonal gradient gives both faces and the slot.
  cairo_pattern_t *head = sheen(x - r, y - r, 2 * r, 2 * r, 139);
  shell_stop(head, 0, shell_mix(m, BLACK, .2), 1);
  shell_stop(head, .38, shell_mix(m, BLACK, .2), 1);
  shell_stop(head, .41, shell_mix(m, BLACK, .64), 1);
  shell_stop(head, .51, shell_mix(m, BLACK, .64), 1);
  shell_stop(head, .56, shell_mix(m, WHITE, .45), 1);
  shell_stop(head, 1, shell_mix(m, WHITE, .45), 1);
  cairo_arc(cr, x, y, r - 1, 0, 2 * G_PI);
  cairo_set_source(cr, head);
  cairo_pattern_destroy(head);
  cairo_fill(cr);
  cairo_restore(cr);
}

void shell_groove(cairo_t *cr, double x, double y, double w) {
  cairo_new_path(cr);
  cairo_rectangle(cr, x, y, w, 1);
  shell_ink(cr, shell_mix(shell.metal, BLACK, .3), 1);
  cairo_fill(cr);
  cairo_rectangle(cr, x, y + 1, w, 1);
  shell_ink(cr, shell_mix(shell.metal, WHITE, .7), 1);
  cairo_fill(cr);
}
