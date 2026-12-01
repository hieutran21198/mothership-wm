package app

import (
	"context"
	"encoding/json"
	"errors"
	"slices"
	"strings"
	"time"
	"unicode"

	"mothership-wm/internal/domainipc"
	"mothership-wm/services/desktopd/internal/agentprovider"
)

type providerModelCatalog interface {
	ModelCatalog(context.Context) ([]agentprovider.Model, error)
}

// CoordinatorModels reads native metadata on demand, outside the state lock.
// Model discovery never starts a provider turn or changes the journal.
func (s *Service) CoordinatorModels(ctx context.Context, id string) ([]domainipc.PreviewModel, error) {
	s.mu.Lock()
	p := s.coordinatorPreview
	if p == nil || p.native == nil {
		s.mu.Unlock()
		return nil, ErrCoordinatorPreviewDisabled
	}
	provider, available := p.provider(id)
	s.mu.Unlock()
	if !available {
		return nil, errors.New("the provider is unavailable")
	}
	catalog, ok := provider.Runtime.(providerModelCatalog)
	if !ok {
		return nil, nil
	}
	ctx, cancel := context.WithTimeout(ctx, 5*time.Second)
	defer cancel()
	models, err := catalog.ModelCatalog(ctx)
	if err != nil {
		return nil, err
	}
	return previewModels(models), nil
}

func previewModels(models []agentprovider.Model) []domainipc.PreviewModel {
	choices := make([]domainipc.PreviewModel, 0, len(models))
	seen := make(map[string]bool)
	budget := domainipc.MaxPacket - 1024
	for _, model := range models {
		if !validCatalogValue(model.ID) || seen[model.ID] {
			continue
		}
		choice := domainipc.PreviewModel{
			ID: model.ID, Label: providerText(model.Label, 128), Default: model.Default,
		}
		if strings.TrimSpace(choice.Label) == "" {
			choice.Label = model.ID
		}
		for _, effort := range model.Efforts {
			if len(choice.Efforts) >= 16 {
				break
			}
			if validCatalogValue(effort) && !slices.Contains(choice.Efforts, effort) {
				choice.Efforts = append(choice.Efforts, effort)
			}
		}
		if slices.Contains(choice.Efforts, model.DefaultEffort) {
			choice.DefaultEffort = model.DefaultEffort
		}
		encoded, _ := json.Marshal(choice)
		if len(encoded)+1 > budget {
			break
		}
		budget -= len(encoded) + 1
		seen[choice.ID] = true
		choices = append(choices, choice)
	}
	return choices
}

func validCatalogValue(value string) bool {
	return value != "" && len(value) <= 120 && !strings.ContainsFunc(value, func(r rune) bool {
		return unicode.IsControl(r) || unicode.IsSpace(r) || r == ','
	})
}
