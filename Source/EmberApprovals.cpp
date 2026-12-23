#include "EmberApprovals.h"

namespace Ember
{
	Policy Approvals::GetPolicy(std::string_view key) const
	{
		for (auto& rule : approvalRules)
		{
			if (key != rule.key) continue;
			if (mode == ApprovalMode::Ask)
			{
				return rule.minimum == Policy::Automatic ? Policy::Task : rule.minimum;
			}
			if (mode == ApprovalMode::Custom)
			{
				auto it = custom.find(rule.key);
				if (it != custom.end() && it->second >= rule.minimum) return it->second;
			}
			return rule.minimum;
		}
		return Policy::Ask;
	}
}
