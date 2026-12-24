//go:build linux && cgo && wlroots

#include "window-icon.h"
#include <drm_fourcc.h>
#include <errno.h>
#include <stdlib.h>
#include <unistd.h>
#include <wlr/interfaces/wlr_buffer.h>

struct icon_pixels {struct wlr_buffer buffer; size_t stride; unsigned char data[];};

static bool icon_pixels_read(struct wlr_buffer *buffer,uint32_t flags,void **data,uint32_t *format,size_t *stride) {
	if(flags&WLR_BUFFER_DATA_PTR_ACCESS_WRITE) return false;
	struct icon_pixels *pixels=wl_container_of(buffer,pixels,buffer);
	*data=pixels->data;
	*stride=pixels->stride;
	*format=DRM_FORMAT_ARGB8888;
	return true;
}
static void icon_pixels_end(struct wlr_buffer *buffer) {(void)buffer;}
static void icon_pixels_destroy(struct wlr_buffer *buffer) {
	struct icon_pixels *pixels=wl_container_of(buffer,pixels,buffer);
	free(pixels);
}
static const struct wlr_buffer_impl icon_pixels_impl={
	.destroy=icon_pixels_destroy,
	.begin_data_ptr_access=icon_pixels_read,
	.end_data_ptr_access=icon_pixels_end,
};

struct wlr_buffer *window_icon_read(int fd,unsigned size) {
	if(fd<0 || !size || size>WINDOW_ICON_MAX) return NULL;
	const size_t stride=(size_t)size*4,length=stride*size;
	struct icon_pixels *pixels=calloc(1,sizeof(*pixels)+length);
	if(!pixels) return NULL;
	// Read rather than map: a sender that truncates its file cannot fault us.
	for(size_t done=0;done<length;) {
		ssize_t n=pread(fd,pixels->data+done,length-done,(off_t)done);
		if(n<0 && errno==EINTR) continue;
		if(n<=0) {free(pixels);return NULL;}
		done+=(size_t)n;
	}
	pixels->stride=stride;
	wlr_buffer_init(&pixels->buffer,&icon_pixels_impl,(int)size,(int)size);
	return &pixels->buffer;
}
