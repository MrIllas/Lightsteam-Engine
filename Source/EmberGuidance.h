#pragma once
#include <string>
#include <string_view>

namespace Ember
{
	// Small models assume Unity unless every prompt says how Lightsteam scripts differ.
	extern const std::string_view engineGuide;
	extern const std::string_view projectGuide;

	// Suggests Lightsteam replacements for Unity names quoted in C# compiler errors.
	std::string UnityCorrections(std::string_view errors);
}
