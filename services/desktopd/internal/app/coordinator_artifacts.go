package app

import (
	"crypto/sha256"
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"slices"
	"strings"
	"unicode"

	"mothership-wm/internal/domainipc"
	"mothership-wm/internal/workspacefile"
)

// Return a local locator only for the exact evidence the ship returned.
// The Panel reads the file under that root and verifies the digest before
// displaying any bytes. Document and image contents stay off desktop IPC.
func (s *Service) CoordinatorArtifact(q domainipc.PreviewArtifactQuery) (domainipc.PreviewArtifactLocation, error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	var empty domainipc.PreviewArtifactLocation
	p := s.coordinatorPreview
	if p == nil || p.native == nil || q.Attempt <= 0 || len(q.Digest) != 64 || !filepath.IsLocal(q.Path) {
		return empty, errors.New("no matching returned file")
	}
	found := false
	for i := len(p.events) - 1; i >= 0; i-- {
		e := p.events[i]
		if e.Objective != q.Objective {
			continue
		}
		switch e.Kind {
		case "result":
			if e.Node == q.Node && e.Attempt == q.Attempt {
				found = slices.ContainsFunc(e.Artifacts, func(a domainipc.PreviewArtifact) bool { return a.Path == q.Path && a.Digest == q.Digest })
			}
		case "interpreted":
			if !found {
				return empty, errors.New("no matching returned file")
			}
			valid := slices.ContainsFunc(e.Targets, func(t domainipc.PreviewTarget) bool { return t.Node == q.Node && s.previewTargetCurrent(t) })
			ship, err := p.resolveProviderShip(q.Node)
			if !valid || err != nil || e.Workspace != ship.Workspace {
				return empty, errors.New("the original ship workspace is unavailable")
			}
			return domainipc.PreviewArtifactLocation{Workspace: e.Workspace, Path: q.Path, Digest: q.Digest}, nil
		}
	}
	return empty, errors.New("no matching returned file")
}

// Capture only files explicitly returned by the ship. Later workspace edits
// cannot silently change the evidence attached to a reviewed result.
func captureProviderArtifacts(workspace, result string) []domainipc.PreviewArtifact {
	var paths []string
	for line := range strings.SplitSeq(result, "\n") {
		path, ok := strings.CutPrefix(strings.TrimSpace(line), "Artifact:")
		if !ok {
			continue
		}
		path = strings.TrimSpace(path)
		if path == "" || len(path) > 200 || strings.ContainsFunc(path, unicode.IsControl) || slices.Contains(paths, path) {
			continue
		}
		paths = append(paths, path)
		if len(paths) == 3 {
			break
		}
	}
	if len(paths) == 0 {
		return nil
	}
	root, err := os.OpenRoot(workspace)
	if err == nil {
		defer root.Close()
	}
	var artifacts []domainipc.PreviewArtifact
	for _, path := range paths {
		a := domainipc.PreviewArtifact{Path: path, Status: "Workspace unavailable"}
		if root != nil {
			a = snapshotArtifact(root, path)
		}
		artifacts = append(artifacts, a)
	}
	return artifacts
}

func snapshotArtifact(root *os.Root, path string) domainipc.PreviewArtifact {
	a := domainipc.PreviewArtifact{Path: path, Status: "Unavailable in the ship workspace"}
	data, err := workspacefile.Read(root, path)
	if err != nil {
		a.Status = err.Error()
		return a
	}
	a.Digest = fmt.Sprintf("%x", sha256.Sum256(data))
	if !workspacefile.IsText(data) {
		a.Status = "Binary file recorded · SHA-256 available"
		return a
	}
	a.Status = "Captured text"
	a.Excerpt = providerPacketText(providerText(string(data), 1250), 1450)
	if a.Excerpt != string(data) {
		a.Status = "Captured excerpt"
	}
	return a
}
