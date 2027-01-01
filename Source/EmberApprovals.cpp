#include "EmberApprovals.h"

namespace Ember
{
	Policy Approvals::GetPolicy(std::string_view key, bool requestedVaultAsset) const
	{
		std::map<std::string, Ember::ApprovalOverride>::const_iterator entry = overrides.find(key);
		if (entry != overrides.end() && entry->second.enabled)
		{
			return entry->second.policy;
		}
		if (key == "vault_inspect" && global == Policy::Automatic && !requestedVaultAsset)
			return Policy::Ask;
		return global;
	}
}
