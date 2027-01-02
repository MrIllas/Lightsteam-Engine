#pragma once
#include "Animation.h"

namespace MotionTools
{
	using Animation::Json;

	void Apply(const Animation::Rig& source, Json& edit, const Json& operation, const Animation::Rig* reference = nullptr);
	Json Analyze(const Animation::Rig& take);
}
