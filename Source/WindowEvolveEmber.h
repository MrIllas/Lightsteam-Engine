#pragma once
#include "EvolveEmberPanel.h"
#include "Window.h"

// Evolve Ember window. Only the user can open it, so it has no Ember permission.
class WindowEvolveEmber : public Window
{
public:
	static constexpr const char* Title = "Evolve Ember";
	explicit WindowEvolveEmber(ModuleAI& ai);
	void Update() override;
	const char* SettingsKey() const override { return "EvolveEmber"; }

	EvolveEmberPanel panel;

private:
	ModuleAI& ai;

	static void SetInitialLayout();
};
