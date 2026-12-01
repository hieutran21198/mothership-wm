package codex

import (
	"context"
	"errors"
	"slices"

	"mothership-wm/services/desktopd/internal/agentprovider"
)

// ModelCatalog reads the installed App Server's model catalog without
// initializing a thread or starting a turn.
func (p *Provider) ModelCatalog(ctx context.Context) ([]agentprovider.Model, error) {
	ctx, cancel := context.WithTimeout(ctx, requestTimeout)
	defer cancel()
	if err := ctx.Err(); err != nil {
		return nil, err
	}
	executable, err := p.resolveExecutable()
	if err != nil {
		return nil, err
	}
	server, err := openServer(executable, "")
	if err != nil {
		return nil, err
	}
	defer server.close()
	if err := server.initialize(ctx); err != nil {
		return nil, err
	}

	var models []agentprovider.Model
	seenModels := make(map[string]bool)
	seenCursors := make(map[string]bool)
	params := map[string]any{"limit": 50}
	for {
		var page struct {
			Data       []catalogModel
			NextCursor string
		}
		if err := server.call(ctx, "model/list", params, &page); err != nil {
			return nil, err
		}
		for _, entry := range page.Data {
			model := entry.model()
			if model.ID != "" && !seenModels[model.ID] {
				models = append(models, model)
				seenModels[model.ID] = true
			}
		}
		if page.NextCursor == "" {
			return models, nil
		}
		if seenCursors[page.NextCursor] {
			return nil, errors.New("Codex model catalog repeated a pagination cursor")
		}
		seenCursors[page.NextCursor] = true
		params["cursor"] = page.NextCursor
	}
}

type catalogModel struct {
	ID, Model, DisplayName, DefaultReasoningEffort string
	IsDefault                                      bool
	SupportedReasoningEfforts                      []struct{ ReasoningEffort string }
}

func (entry catalogModel) model() agentprovider.Model {
	// Model is the provider slug accepted by turn/start. Id describes the
	// catalog entry, which can differ from the slug.
	id := entry.Model
	if id == "" {
		id = entry.ID
	}
	label := entry.DisplayName
	if label == "" {
		label = id
	}
	model := agentprovider.Model{ID: id, Label: label, DefaultEffort: entry.DefaultReasoningEffort, Default: entry.IsDefault}
	for _, choice := range entry.SupportedReasoningEfforts {
		effort := choice.ReasoningEffort
		if effort != "" && !slices.Contains(model.Efforts, effort) {
			model.Efforts = append(model.Efforts, effort)
		}
	}
	return model
}
