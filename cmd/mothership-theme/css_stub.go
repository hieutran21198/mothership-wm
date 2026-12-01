//go:build !gtk

package main

import "errors"

func checkCSS(string) error {
	return errors.New("build mothership-theme with -tags gtk in the panel-native profile for GTK4 validation")
}

func exchangePaths(a, b string) error { return errors.New("GTK build required") }
