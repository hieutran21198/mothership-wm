package main

import (
	"context"
	"encoding/json"
	"fmt"
	"os"
	"path/filepath"

	"mothership-wm/internal/domainipc"
	"mothership-wm/services/desktopd/internal/agentprovider/claude"
	"mothership-wm/services/desktopd/internal/agentprovider/codex"
	"mothership-wm/services/desktopd/internal/app"
)

func configureCoordinator(ctx context.Context, service *app.Service) error {
	journal := os.Getenv(domainipc.CoordinatorPreviewEnv)
	if journal == "" {
		return nil
	}
	if os.Getenv(domainipc.CoordinatorProvidersEnv) != "1" {
		return service.UseCoordinatorPreview(journal)
	}

	codexPath := os.Getenv("MOTHERSHIP_CODEX_APP_SERVER")
	if codexPath == "" {
		codexPath = "codex"
	}
	codexProvider := codex.New(codexPath)
	claudeProvider := claude.New(claudeRunnerPath())
	codexErr := codexProvider.Available()
	claudeErr := claudeProvider.Available()
	config := app.CoordinatorConfig{Providers: []app.CoordinatorProvider{
		{PreviewProvider: providerAvailability("codex", "Codex", codexErr), Runtime: codexProvider},
		{PreviewProvider: providerAvailability("claude", "Claude", claudeErr), Runtime: claudeProvider},
	}}
	if file := os.Getenv("MOTHERSHIP_COORDINATOR_WORKSPACES"); file != "" {
		payload, err := os.ReadFile(file)
		if err != nil {
			return fmt.Errorf("read ship workspaces: %w", err)
		}
		if err := json.Unmarshal(payload, &config.Ships); err != nil {
			return fmt.Errorf("parse ship workspaces: %w", err)
		}
	}
	return service.UseCoordinatorProviders(ctx, journal, config)
}

func claudeRunnerPath() string {
	if override := os.Getenv("MOTHERSHIP_CLAUDE_AGENT_SDK_RUNNER"); override != "" {
		return override
	}
	executable, err := os.Executable()
	if err != nil {
		return ""
	}
	return filepath.Join(filepath.Dir(executable), "agentproviders", "claude", "runner.mjs")
}

func providerAvailability(id, label string, err error) domainipc.PreviewProvider {
	provider := domainipc.PreviewProvider{ID: id, Label: label, Available: err == nil}
	if err != nil {
		provider.Reason = err.Error()
	}
	return provider
}
