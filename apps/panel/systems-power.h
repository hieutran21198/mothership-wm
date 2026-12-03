#ifndef MOTHERSHIP_SYSTEMS_POWER_H
#define MOTHERSHIP_SYSTEMS_POWER_H
#include <gio/gio.h>

// Power for the Systems board and the Home PWR readout. UPower reports the
// battery, power-profiles-daemon owns the profile, logind sets the backlight
// for this session, and the WM applies Night watch as a gamma table. Each
// service is optional; a missing one names itself.
enum power_battery { POWER_LOADING, POWER_NO_SERVICE, POWER_NO_BATTERY, POWER_BATTERY };
enum power_charge { POWER_DISCHARGING, POWER_CHARGING, POWER_FULL };
enum power_night { NIGHT_OFF, NIGHT_ON, NIGHT_WATCH };
enum { POWER_RESERVE_PERCENT=20, POWER_LOW_PERCENT=10, POWER_HISTORY_MAX=128 };

struct power_sample { gint64 time; double percent; };

struct power_info {
	enum power_battery battery;
	enum power_charge charge;
	double percent;
	gint64 to_empty,to_full;   // seconds; 0 when UPower does not know
	double health;             // percent of design capacity, or < 0
	int cycles;                // or < 0
	const char *critical;      // UPower's critical action, e.g. "Hibernate", or NULL
	const struct power_sample *history;
	int history_len;
	// power-profiles-daemon
	gboolean profiles;
	const char *profile,*pending_profile,*profile_error,*degraded;
	gboolean has_performance;
	// backlight
	gboolean backlight;
	const char *backlight_name,*backlight_error;
	int brightness_percent;
	// Night watch
	enum power_night night;
	int kelvin,watch_start,watch_end; // start and end in minutes after midnight
	gboolean night_available,night_active;
	// Why Night watch is unavailable: a nested session, an output without a
	// gamma table, or a table the display driver refused.
	gboolean native,night_refused;
	const char *night_error;
};

// Session-long watch; changed runs on the GTK thread after any change.
void power_watch(void (*changed)(void));
const struct power_info *power_info(void);
// The board is showing Power: read the backlight and refresh the history.
void power_refresh(void);
void power_set_profile(const char *profile);
void power_set_brightness(int percent);
// A brightness key or A / D: one 5% step.
void power_brightness_step(int step);
// From the user configuration (Go): applies the schedule.
void power_night_configure(int mode,int kelvin,int start_min,int end_min);
// From the board: saves through Go, then applies.
void power_night_set(int mode,int kelvin);
// From the WM's night_watch_available event.
void power_night_available(gboolean available);
// From the WM's display_available event: this session drives the display.
void power_native(gboolean native);
// Ask the WM again after it refused a gamma table.
void power_night_retry(void);
// The GTK animation setting, for the Night watch ramp.
void power_set_motion(gboolean motion);
#endif
