#include "EmberWindows.h"

namespace Ember
{
	Permissions WindowBit(std::string_view title)
	{
		for (auto panel : panels)
		{
			if (title == panel.title) return panel.bit;
		}
		return 0;
	}
}
