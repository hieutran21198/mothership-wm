package main

import "strings"

// pinNoticeBody describes a new comms pin for the notification log.
func pinNoticeBody(app, title string) string {
	subject := app
	if t := strings.TrimSpace(title); t != "" {
		subject += " — " + t
	}
	return subject + " appears beside its ship on Home. Meta + P unpins."
}
