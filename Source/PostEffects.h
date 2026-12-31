#pragma once

#include "PostSettings.h"
#include "Nlohmann/json.hpp"
#include <span>
#include <string_view>
#include <variant>

// One adjustable value of a built-in effect.
struct PostField
{
	using Json = nlohmann::ordered_json;
	using Color = std::array<float, 3>;
	using Palette = std::vector<Color>;
	using Member = std::variant<float PostSettings::*, int PostSettings::*, bool PostSettings::*, Color PostSettings::*,
		std::string PostSettings::*, Palette PostSettings::*>;

	const char* key;
	Member member;
	float low = 0, high = 1;
	// Zero turns the field off. Any other value starts here.
	float least = 0;
	float step = .01f;
	const char* unit = "";
	const char* tooltip = "";
	// Pick a color instead of three numbers.
	bool swatch = false;
	// Polyx draws it too.
	bool polyx = true;

	Json Save(const PostSettings& settings) const;
	// Throws when the value has the wrong type or leaves the range.
	void Load(PostSettings& settings, const Json& value) const;
	void Copy(const PostSettings& source, PostSettings& target) const;
};

struct PostEffect
{
	// Identifies the effect in assets and scripts.
	const char* name;
	const char* label;
	const char* group;
	const char* tooltip;
	std::vector<PostField> fields;
	// Whether these values change the picture.
	bool (*active)(const PostSettings& settings);
	// Turns the effect on with a moderate look. A new effect starts with these values.
	void (*start)(PostSettings& settings);

	const PostField* Find(std::string_view key) const;
	bool Polyx() const;
};

// The only list of built-in effects, in drawing order. Assets, the pipelines and the editor read it.
// Resolve.shader and Bloom.shader apply the values.
namespace PostEffects
{
	constexpr size_t maximumColors = 16;

	std::span<const PostEffect> All();
	const PostEffect* Find(std::string_view name);
	// Resets what Polyx cannot draw on its pixel grid.
	void KeepPolyx(PostSettings& settings);
}
