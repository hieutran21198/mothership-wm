package nodestate

import (
	"encoding/json"
	"errors"
	"fmt"
	"os"
	"path/filepath"

	"mothership-wm/services/desktopd/internal/domain"
)

const renameJournal = ".rename"

type nodeRename struct{ From, To string }

// Rename stages both destination files before removing the old record. The
// journal lets Open recover either side of that commit after interruption.
func (s Store) Rename(from string, n domain.Node) error {
	if !domain.ValidName(from) || !domain.ValidName(n.Name) || from == n.Name {
		return errors.New("invalid Node rename")
	}
	if err := s.finishRename(); err != nil {
		return err
	}
	oldRecord := filepath.Join(s.dir, from+".json")
	if _, err := os.Lstat(oldRecord); err != nil {
		return err
	}
	for _, path := range []string{filepath.Join(s.dir, n.Name+".json"), s.loadoutPath(n.Name)} {
		_, err := os.Lstat(path)
		if err == nil {
			return fmt.Errorf("Node destination file already exists: %s", filepath.Base(path))
		}
		if !errors.Is(err, os.ErrNotExist) {
			return err
		}
	}
	journal, err := json.Marshal(nodeRename{From: from, To: n.Name})
	if err != nil {
		return err
	}
	if err := writeAtomic(s.dir, "rename-*", renameJournal, journal); err != nil {
		return err
	}
	// Keep the original loadout intact until commit, including its saved time.
	if err := os.Link(s.loadoutPath(from), s.loadoutPath(n.Name)); err != nil && !errors.Is(err, os.ErrNotExist) {
		return errors.Join(err, s.finishRename())
	}
	if err := s.saveRecord(n); err != nil {
		return errors.Join(err, s.finishRename())
	}
	if err := os.Remove(oldRecord); err != nil {
		return errors.Join(err, s.finishRename())
	}
	// The rename has committed. A later write or Open retries cleanup if needed.
	_ = s.finishRename()
	return nil
}

func (s Store) finishRename() error {
	journal := filepath.Join(s.dir, renameJournal)
	data, err := readBounded(journal)
	if errors.Is(err, os.ErrNotExist) {
		return nil
	}
	if err != nil {
		return err
	}
	var r nodeRename
	if json.Unmarshal(data, &r) != nil || !domain.ValidName(r.From) || !domain.ValidName(r.To) || r.From == r.To {
		return errors.New("invalid Node rename journal")
	}
	removeLoadout := r.From
	if _, err := os.Lstat(filepath.Join(s.dir, r.From+".json")); err == nil {
		removeLoadout = r.To
		if err := os.Remove(filepath.Join(s.dir, r.To+".json")); err != nil && !errors.Is(err, os.ErrNotExist) {
			return err
		}
	} else if !errors.Is(err, os.ErrNotExist) {
		return err
	}
	if err := os.Remove(s.loadoutPath(removeLoadout)); err != nil && !errors.Is(err, os.ErrNotExist) {
		return err
	}
	return os.Remove(journal)
}
