#pragma once
#include "JsonUtils.h"
#include <vector>
#include <string>

namespace Inspector
{
	using Json = nlohmann::ordered_json;
	bool Match(const std::string& text, const std::string& filter);
	std::string Label(const std::string& key);
	bool Toggle(const char* label, bool& value, bool mixed);

	// A row owns its label, resize handle and ID scope. Controls use the space
	// to the right, including taller editors such as arrays and curves.
	struct Row
	{
		Row(const std::string& label, float& column, bool overridden = false, bool numeric = false);
		~Row();
		float drag = 0;
		bool context = false;
	};

	// Dragging applies a delta to each target. Typing assigns an absolute
	// value, even if it equals the first object's previous value.
	bool Number(const std::vector<Json*>& cells, float delta, double min = -1.e30, double max = 1.e30, double step = .02,
				const std::string& unit = {}, bool integer = false);
	bool Vector(const std::vector<Json*>& values, const std::vector<std::string>& axes, float delta, bool integer = false,
				double minimum = -1.e30);
	void Merge(Json& target, const Json& before, const Json& after);
} // namespace Inspector
