#pragma once
#include "Animation.h"

namespace Animation
{
	void ValidateSettings(const Json& data, bool timeline);
	void ValidateEdit(const Json& edit);
}

