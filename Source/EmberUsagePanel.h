#pragma once
#include "EmberUsage.h"

class ModuleAI;
namespace Ember
{
	class Operation;
}

// The Usage page in Configuration: tokens and estimated cost of the open project.
class EmberUsagePanel
{
public:
	~EmberUsagePanel();
	void Draw(ModuleAI& ai);
	static void DrawPlanCard(const Ember::PlanUsage& plan);

private:
	void DrawPlanUsage(ModuleAI& ai);
	void DrawRange();

	std::shared_ptr<Ember::Operation> planRequest;
	std::optional<Ember::PlanUsage> snapshot;
	std::string planProfile;
	int lastFrame = -1;
	double nextRefresh = 0;
	int range = 30; // Days in the chart. 0 covers everything since the first request.
};
