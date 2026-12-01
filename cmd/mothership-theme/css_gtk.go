//go:build gtk

package main

/*
#cgo pkg-config: gtk4
#define _GNU_SOURCE
#include <stdio.h>
#include <fcntl.h>
#include <linux/fs.h>
#include <gtk/gtk.h>
#include <stdlib.h>
static void parse_error(GtkCssProvider *p,GtkCssSection *section,const GError *error,gpointer data){
 (void)p;
 if(error->domain==GTK_CSS_PARSER_WARNING)return;
 char **message=data;
 if(!*message)*message=g_strdup_printf("line %zu: %s",gtk_css_section_get_start_location(section)->lines+1,error->message);
}
static char *check_css(const char *path){
 gtk_init_check();
 char *error=NULL;
 GtkCssProvider *p=gtk_css_provider_new();
 g_signal_connect(p,"parsing-error",G_CALLBACK(parse_error),&error);
 gtk_css_provider_load_from_path(p,path);
 g_object_unref(p);return error;
}
*/
import "C"
import (
	"fmt"
	"runtime"
	"unsafe"
)

func init() { runtime.LockOSThread() }
func checkCSS(path string) error {
	s := C.CString(path)
	defer C.free(unsafe.Pointer(s))
	e := C.check_css(s)
	if e == nil {
		return nil
	}
	defer C.g_free(C.gpointer(e))
	return fmt.Errorf("%s: %s", path, C.GoString(e))
}

// Swap the verified old directory and the prepared alias in one filesystem operation.
func exchangePaths(a, b string) error {
	x, y := C.CString(a), C.CString(b)
	defer C.free(unsafe.Pointer(x))
	defer C.free(unsafe.Pointer(y))
	v, err := C.renameat2(C.AT_FDCWD, x, C.AT_FDCWD, y, C.RENAME_EXCHANGE)
	if v != 0 {
		return err
	}
	return nil
}
