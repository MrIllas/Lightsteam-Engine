#pragma once
#include "EmberUsage.h"

class ModuleAI;

// The Usage page in Configuration: tokens and estimated cost of the open project.
class EmberUsagePanel
{
public:
	void Draw(const ModuleAI& ai);

private:
	void DrawRange();

	int range = 30; // Days in the chart. 0 covers everything since the first request.
};
