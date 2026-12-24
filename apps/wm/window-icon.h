#ifndef MOTHERSHIP_WINDOW_ICON_H
#define MOTHERSHIP_WINDOW_ICON_H
struct wlr_buffer;
// The Panel owns icon lookup. This copies one square premultiplied ARGB8888
// icon out of its fd, or returns NULL for a short or invalid image. The
// caller owns the buffer and releases it with wlr_buffer_drop.
enum { WINDOW_ICON_MAX=128 };
struct wlr_buffer *window_icon_read(int fd,unsigned size);
#endif
