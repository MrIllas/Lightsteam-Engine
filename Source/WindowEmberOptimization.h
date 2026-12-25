#pragma once
#include "EmberOptimizerPanel.h"
#include "Window.h"

// Self-optimization of Ember. Only the user can open it, so it has no Ember permission.
class WindowEmberOptimization : public Window
{
public:
	static constexpr const char* Title = "Ember Optimization";
	explicit WindowEmberOptimization(ModuleAI& ai);
	void Update() override;
	const char* SettingsKey() const override { return "EmberOptimization"; }

	EmberOptimizerPanel panel;

private:
	ModuleAI& ai;

	static void SetInitialLayout();
};
