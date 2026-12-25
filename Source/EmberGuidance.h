#pragma once
#include <string>
#include <string_view>

namespace Ember
{
	// Small models assume Unity unless every prompt says how Lightsteam scripts differ.
	extern const std::string_view nodeGuide;
	extern const std::string_view engineGuide;
	extern const std::string_view projectGuide;

	struct Harness;
	// The built-in guides, or the tuned text that replaces them.
	std::string EngineGuide(const Harness& harness);
	std::string ProjectGuide(const Harness& harness);
	std::string WorkGuide(const Harness& harness, bool autoTesting);
	std::string DefaultWorkGuide();
	// Tuned rules, followed by the safety rules whenever any text was tuned.
	std::string ExtraRules(const Harness& harness);

	// Suggests Lightsteam replacements for Unity names quoted in C# compiler errors.
	std::string UnityCorrections(std::string_view errors);
}
