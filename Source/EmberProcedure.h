#pragma once
#include "EmberActions.h"

namespace Ember
{
	bool ProcedureAction(std::string_view action);
	void CompileProcedure(Step& step, const ToolGroups* selected);
}
