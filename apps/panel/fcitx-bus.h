#ifndef MOTHERSHIP_FCITX_BUS_H
#define MOTHERSHIP_FCITX_BUS_H

// Reads and switches Fcitx 5's current input method on the application bus.
// Fcitx owns the state; each read is reported to panelInputMethodReport.
void fcitx_bus_connect(const char *address);
void fcitx_bus_disconnect(void);
// The method a click selects next, from the last report ("" for none).
void fcitx_bus_set_next(const char *unique_name);
// Request the next method; the label changes only with the next read.
void fcitx_bus_switch(void);

#endif
