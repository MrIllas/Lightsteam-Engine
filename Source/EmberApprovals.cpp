#include "EmberApprovals.h"

namespace Ember
{
	Policy Approvals::GetPolicy(std::string_view key) const
	{
		auto entry = overrides.find(key);
		if (entry != overrides.end() && entry->second.enabled)
		{
			return entry->second.policy;
		}
		return global;
	}
}
