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
static cairo_surface_t *frame, *key;
static cairo_surface_t *load(const char *path) {
  if (!path || !*path)
    return NULL;
  cairo_surface_t *s = cairo_image_surface_create_from_png(path);
  if (cairo_surface_status(s) == CAIRO_STATUS_SUCCESS)
    return s;
  cairo_surface_destroy(s);
  return NULL;
}
void shell_load_materials(const char *rim, const char *button) {
  if (frame)
    cairo_surface_destroy(frame);
  if (key)
    cairo_surface_destroy(key);
  frame = load(rim);
  key = load(button);
}
// Source and destination cuts keep corner details independent of window size.
static bool nine(cairo_t *cr, cairo_surface_t *s, double w, double h, int sx,
                 int st, int sb, double dx, double dt, double db, bool center) {
  if (!s || w <= 0 || h <= 0)
    return false;
  int iw = cairo_image_surface_get_width(s),
      ih = cairo_image_surface_get_height(s);
  if (iw <= 2 * sx || ih <= st + sb)
    return false;
  dx = fmin(dx, w / 2);
  double scale = fmin(1, h / (dt + db));
  dt *= scale;
  db *= scale;
  double x[] = {0, dx, w - dx, w}, y[] = {0, dt, h - db, h};
  int u[] = {0, sx, iw - sx, iw}, v[] = {0, st, ih - sb, ih};
  for (int j = 0; j < 3; j++)
    for (int i = 0; i < 3; i++) {
      if ((!center && i == 1 && j == 1) || x[i + 1] <= x[i] || y[j + 1] <= y[j])
        continue;
      cairo_save(cr);
      cairo_new_path(cr);
      cairo_rectangle(cr, x[i], y[j], x[i + 1] - x[i], y[j + 1] - y[j]);
      cairo_clip(cr);
      cairo_translate(cr, x[i], y[j]);
      cairo_scale(cr, (x[i + 1] - x[i]) / (u[i + 1] - u[i]),
                  (y[j + 1] - y[j]) / (v[j + 1] - v[j]));
      cairo_set_source_surface(cr, s, -u[i], -v[j]);
      cairo_paint(cr);
      cairo_restore(cr);
    }
  return true;
}
bool shell_frame_material(cairo_t *cr, int w, int h, int top, int edge,
                          int foot) {
  return nine(cr, frame, w, h, 48, 75, 45, edge * 1.6, top * 1.40, foot * 1.43,
              false);
}
bool shell_key_material(cairo_t *cr, double x, double y, double w, double h) {
  cairo_save(cr);
  cairo_translate(cr, x, y);
  bool painted = nine(cr, key, w, h, 12, 8, 10, 5, 3, 4, true);
  cairo_restore(cr);
  return painted;
}
