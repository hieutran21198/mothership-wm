package main

import (
	"bufio"
	"context"
	"fmt"
	"io"
	"os"

	"mothership-wm/internal/transmit"
)

// transmitPick is the ScreenCast backend's chooser: candidates on stdin, the
// chosen line on stdout, nothing for a cancel. The Panel draws the picker.
func transmitPick(args []string, in io.Reader, out, errOut io.Writer) int {
	if len(args) != 1 {
		fmt.Fprintln(errOut, "usage: mothership transmit-pick SOCKET")
		return 2
	}
	var lines []string
	scanner := bufio.NewScanner(in)
	scanner.Buffer(make([]byte, 64*1024), 1024*1024)
	for scanner.Scan() {
		lines = append(lines, scanner.Text())
	}
	sources := transmit.Parse(lines)
	if len(sources) == 0 {
		fmt.Fprintln(errOut, "mothership: nothing to transmit")
		return 1
	}
	choice, err := transmit.Pick(context.Background(), args[0], sources)
	if err != nil {
		fmt.Fprintln(errOut, "mothership:", err)
		return 1
	}
	if choice != "" {
		fmt.Fprintln(out, choice)
	}
	return 0
}

func fileExists(path string) bool {
	info, err := os.Stat(path)
	return err == nil && info.Mode().IsRegular()
}
