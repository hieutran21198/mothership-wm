// mothership-theme validates portable packs and publishes immutable user copies.
package main

import (
	"errors"
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"syscall"

	"mothership-wm/themes"
)

func main() {
	if len(os.Args) != 3 {
		fmt.Fprintln(os.Stderr, "usage: mothership-theme validate|install|select|apply PACK_DIRECTORY")
		os.Exit(2)
	}
	if err := run(os.Args[1], os.Args[2]); err != nil {
		fmt.Fprintln(os.Stderr, "theme:", err)
		os.Exit(1)
	}
}

func dataHome() (string, error) {
	if d := os.Getenv("XDG_DATA_HOME"); filepath.IsAbs(d) {
		return d, nil
	}
	h, err := os.UserHomeDir()
	return filepath.Join(h, ".local", "share"), err
}

func writeSelection(dir string) error {
	name, err := themes.SelectionPath()
	if err != nil {
		return err
	}
	if err = os.MkdirAll(filepath.Dir(name), 0755); err != nil {
		return err
	}
	f, err := os.CreateTemp(filepath.Dir(name), ".shell-theme-*")
	if err != nil {
		return err
	}
	defer os.Remove(f.Name())
	_, err = fmt.Fprintln(f, dir)
	cerr := f.Close()
	if err != nil {
		return err
	}
	if cerr != nil {
		return cerr
	}
	return os.Rename(f.Name(), name)
}

func run(op, from string) error {
	if op != "validate" && op != "install" && op != "select" && op != "apply" {
		return fmt.Errorf("unknown command %q", op)
	}
	parent := ""
	var home string
	if op != "validate" {
		var err error
		home, err = dataHome()
		if err != nil {
			return err
		}
		parent = filepath.Join(home, "mothership-wm", "packs")
		if err = os.MkdirAll(parent, 0755); err != nil {
			return err
		}
	}
	stage, err := os.MkdirTemp(parent, ".theme-*")
	if err != nil {
		return err
	}
	defer os.RemoveAll(stage)
	hash, err := snapshot(from, stage)
	if err != nil {
		return err
	}
	pack, err := check(stage)
	if err != nil {
		return err
	}
	if op == "validate" {
		fmt.Printf("Valid %s pack with shell and GTK4 theme %s\n", pack.ID, pack.GTK)
		return nil
	}
	// Serialize both aliases for this user's local installs.
	lock, err := os.OpenFile(filepath.Join(parent, ".install.lock"), os.O_CREATE|os.O_RDWR, 0600)
	if err != nil {
		return err
	}
	defer lock.Close()
	if err = syscall.Flock(int(lock.Fd()), syscall.LOCK_EX); err != nil {
		return err
	}
	dest := filepath.Join(parent, pack.ID+"-"+hash)
	gtkDir := filepath.Join(home, "themes")
	if err = os.MkdirAll(gtkDir, 0755); err != nil {
		return err
	}
	// Each GTK alias points into one snapshot. An existing user theme is never overwritten.
	legacy := map[string]bool{}
	for _, suffix := range []string{"", "-Framed"} {
		alias := filepath.Join(gtkDir, pack.GTK+suffix)
		current, err := os.Readlink(alias)
		if errors.Is(err, os.ErrNotExist) {
			continue
		}
		if err != nil {
			if pack.ID == "classic" && pack.GTK == "Mothership-Analog" && legacyClassic(alias, suffix) {
				legacy[suffix] = true
				continue
			}
			return fmt.Errorf("GTK theme path %s already exists; move the existing theme aside before installing", alias)
		}
		if suffix != "" {
			current = filepath.Dir(current)
		}
		old, err := themes.Load(current)
		if err != nil || old.ID != pack.ID || filepath.Dir(current) != parent {
			return fmt.Errorf("%s belongs to another theme", alias)
		}
	}
	if _, err = os.Stat(dest); errors.Is(err, os.ErrNotExist) {
		framed := filepath.Join(stage, "framed", "gtk-4.0")
		if err = os.MkdirAll(framed, 0755); err != nil {
			return err
		}
		for _, name := range []string{"assets", "shell.css"} {
			if _, err := os.Stat(filepath.Join(stage, name)); errors.Is(err, os.ErrNotExist) {
				continue
			}
			if err = os.Symlink(filepath.Join("..", name), filepath.Join(stage, "framed", name)); err != nil {
				return err
			}
		}
		files, err := os.ReadDir(filepath.Join(stage, "gtk-4.0"))
		if err != nil {
			return err
		}
		for _, file := range files {
			if file.Name() == "settings.ini" {
				continue
			}
			if err = os.Symlink(filepath.Join("..", "..", "gtk-4.0", file.Name()), filepath.Join(framed, file.Name())); err != nil {
				return err
			}
		}
		settings, err := os.ReadFile(filepath.Join(stage, "gtk-4.0", "settings.ini"))
		if err != nil && !errors.Is(err, os.ErrNotExist) {
			return err
		}
		// Framed changes only standard GTK decoration ownership.
		lines := strings.Split(string(settings), "\n")
		out := []string{"[Settings]", "gtk-decoration-layout=:"}
		for _, line := range lines {
			v := strings.TrimSpace(line)
			if v != "" && v != "[Settings]" && !strings.HasPrefix(v, "gtk-decoration-layout") {
				out = append(out, line)
			}
		}
		if err = os.WriteFile(filepath.Join(framed, "settings.ini"), []byte(strings.Join(out, "\n")+"\n"), 0644); err != nil {
			return err
		}
		if err = os.Rename(stage, dest); err != nil {
			return err
		}
	} else if err != nil {
		return err
	}
	temp, err := os.MkdirTemp(gtkDir, ".mothership-*")
	if err != nil {
		return err
	}
	defer os.RemoveAll(temp)
	for _, suffix := range []string{"", "-Framed"} {
		target := dest
		if suffix != "" {
			target = filepath.Join(dest, "framed")
		}
		link := filepath.Join(temp, pack.GTK+suffix)
		if err = os.Symlink(target, link); err != nil {
			return err
		}
		alias := filepath.Join(gtkDir, pack.GTK+suffix)
		if legacy[suffix] {
			err = exchangePaths(link, alias)
		} else {
			err = os.Rename(link, alias)
		}
		if err != nil {
			return err
		}
	}
	if op == "apply" {
		command := exec.Command("sh", "-s", "--", pack.GTK, pack.Scheme)
		command.Stdin = strings.NewReader(themes.ApplyGTKScript)
		command.Stderr = os.Stderr
		command.Stdout = os.Stdout
		if err = command.Run(); err != nil {
			return fmt.Errorf("applying GTK settings: %w", err)
		}
	}
	if op == "select" || op == "apply" {
		if err = writeSelection(dest); err != nil {
			return err
		}
	}
	// Machine-readable stdout for the GTK settings adapter.
	fmt.Println(pack.GTK)
	return nil
}
