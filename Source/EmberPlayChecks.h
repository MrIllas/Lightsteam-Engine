#pragma once
#include "ScriptRuntime.h"
#include "MathGeoLib/include/Math/float3.h"
#include <optional>

namespace Ember
{
	class PlayChecks
	{
	public:
		PlayChecks(GameObject* root, const Scripts::Json& checks);
		Scripts::Json Evaluate(GameObject* root) const;

	private:
		const Scripts::Json& checks;
		int firstFrame;
		std::vector<std::optional<float3>> positions;
	};
}
