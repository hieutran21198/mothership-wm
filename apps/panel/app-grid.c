//go:build linux && cgo && panel

#include <fcntl.h>
#include <gio/gdesktopappinfo.h>
#include <unistd.h>
#include <gtk/gtk.h>
#include "app-grid.h"

extern int panelGridAppSupported(char *,char *,int);

static const char *display_name(GDesktopAppInfo *info) {
	return g_app_info_get_display_name(G_APP_INFO(info));
}
static const char *app_id(GDesktopAppInfo *info) {
	return g_app_info_get_id(G_APP_INFO(info));
}
static gboolean verified_candidate(GDesktopAppInfo *info) {
	return GPOINTER_TO_INT(g_object_get_data(G_OBJECT(info),"mothership-launch-supported"))!=0;
}

static int compare_apps(gconstpointer a,gconstpointer b) {
	GDesktopAppInfo *l=*(GDesktopAppInfo *const *)a,*r=*(GDesktopAppInfo *const *)b;
	// Put explicitly supported launch paths first, then sort by name and ID.
	gboolean left=verified_candidate(l), right=verified_candidate(r);
	if(left!=right) return left?-1:1;
	int order=g_utf8_collate(display_name(l),display_name(r));
	return order?order:g_strcmp0(app_id(l),app_id(r));
}
GPtrArray *app_catalog_snapshot(void) {
	GPtrArray *items=g_ptr_array_new_with_free_func(g_object_unref);
	GList *installed=g_app_info_get_all();
	for(GList *n=installed;n;n=n->next) {
		GAppInfo *info=n->data;
		if(!G_IS_DESKTOP_APP_INFO(info) || !g_app_info_should_show(info)) continue;
		const char *id=g_app_info_get_id(info),*name=g_app_info_get_display_name(info);
		if(!id || !*id || !name || !*name) continue;
		const char *bin=g_app_info_get_executable(info);
		int supported=panelGridAppSupported((char *)id,(char *)bin,
			g_desktop_app_info_get_boolean(G_DESKTOP_APP_INFO(info),"DBusActivatable"));
		g_object_set_data(G_OBJECT(info),"mothership-launch-supported",GINT_TO_POINTER(supported));
		g_ptr_array_add(items,g_object_ref(info));
	}
	g_list_free_full(installed,g_object_unref);
	g_ptr_array_sort(items,compare_apps);
	return items;
}
static void desktop_launch_pid(GDesktopAppInfo *app,GPid pid,gpointer data) {
	(void)app;
	*(int *)data=(int)pid;
	g_spawn_close_pid(pid);
}

// Runs in the child between fork and exec: join the Node's reactor so the
// app and everything it starts count for that Node. Writing 0 moves the
// writer itself; open, write and close are async-signal-safe.
static void join_reactor(gpointer data) {
	const char *procs=data;
	int fd=open(procs,O_WRONLY|O_CLOEXEC);
	if(fd<0) return;
	if(write(fd,"0",1)<0) {}
	close(fd);
}

gboolean app_catalog_launch_native(GDesktopAppInfo *app,const char *display,
		const char *bus,const char *token,const char *gtk_theme,const char *cgroup_procs,
		int *pid,GError **error) {
	// Launch Exec with GIO's desktop-entry argument handling. Do not ask
	// an existing desktop's activation service to open the app for us.
	if(!g_app_info_should_show(G_APP_INFO(app)) ||
			g_desktop_app_info_get_boolean(app,"DBusActivatable") ||
			g_desktop_app_info_get_boolean(app,"Terminal") ||
			!g_app_info_get_executable(G_APP_INFO(app)) ||
			!*g_app_info_get_executable(G_APP_INFO(app))) {
		g_set_error_literal(error,G_IO_ERROR,G_IO_ERROR_NOT_SUPPORTED,
			"No standalone Wayland launch for this desktop entry.");
		return FALSE;
	}
	g_autoptr(GAppLaunchContext) context=g_app_launch_context_new();
	const char *unset[]={"DISPLAY","WAYLAND_SOCKET","XDG_ACTIVATION_TOKEN",
		"DESKTOP_STARTUP_ID","QT_QPA_PLATFORM","MOTHERSHIP_GRID_LAUNCH",
		"MOTHERSHIP_REACTOR_ROOT",NULL};
	for(int i=0;unset[i];i++) g_app_launch_context_unsetenv(context,unset[i]);
	if(*token)g_app_launch_context_setenv(context,"MOTHERSHIP_GRID_LAUNCH",token);
	if(*gtk_theme)g_app_launch_context_setenv(context,"GTK_THEME",gtk_theme);
	g_app_launch_context_setenv(context,"WAYLAND_DISPLAY",display);
	g_app_launch_context_setenv(context,"GDK_BACKEND","wayland");
	g_app_launch_context_setenv(context,"QT_QPA_PLATFORM","wayland");
	g_app_launch_context_setenv(context,"DBUS_SESSION_BUS_ADDRESS",
		*bus ? bus : "unix:path=/dev/null");
	*pid=0;
	return g_desktop_app_info_launch_uris_as_manager(app,NULL,context,
		G_SPAWN_SEARCH_PATH_FROM_ENVP|G_SPAWN_STDOUT_TO_DEV_NULL,
		*cgroup_procs?join_reactor:NULL,(gpointer)cgroup_procs,
		desktop_launch_pid,pid,error);
}

GDesktopAppInfo *app_catalog_find(const char *id,const char **executable,int *dbus) {
	GDesktopAppInfo *info=id && *id?g_desktop_app_info_new(id):NULL;
	if(!info) return NULL;
	*executable=g_app_info_get_executable(G_APP_INFO(info));
	if(!*executable) *executable="";
	*dbus=g_desktop_app_info_get_boolean(info,"DBusActivatable");
	return info;
}
// Accept only one installed entry whose ID or StartupWMClass is the app ID;
// an ambiguous match is not a relaunch rule.
char *app_catalog_desktop_id_for(const char *app_id) {
	if(!app_id || !*app_id) return NULL;
	g_autofree char *desktop=g_strconcat(app_id,".desktop",NULL);
	char *found=NULL;
	gboolean ambiguous=FALSE;
	GList *installed=g_app_info_get_all();
	for(GList *n=installed;n && !ambiguous;n=n->next) {
		if(!G_IS_DESKTOP_APP_INFO(n->data)) continue;
		const char *id=g_app_info_get_id(n->data);
		const char *wm_class=g_desktop_app_info_get_startup_wm_class(n->data);
		if(!id || (g_strcmp0(id,desktop)!=0 && g_strcmp0(wm_class,app_id)!=0)) continue;
		if(found && g_strcmp0(found,id)!=0) ambiguous=TRUE;
		else if(!found) found=g_strdup(id);
	}
	g_list_free_full(installed,g_object_unref);
	if(ambiguous) g_clear_pointer(&found,g_free);
	return found;
}
char *app_catalog_name(const char *id) {
	g_autoptr(GDesktopAppInfo) info=id && *id?g_desktop_app_info_new(id):NULL;
	return g_strdup(info?g_app_info_get_display_name(G_APP_INFO(info)):id);
}
