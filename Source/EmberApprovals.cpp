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
		if (key == "vault_inspect" && global == Policy::Automatic) return Policy::Ask;
		return global;
	}
}
