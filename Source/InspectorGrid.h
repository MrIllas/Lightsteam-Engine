#pragma once
#include "Component.h"
#include <vector>
#include <string>

struct GameConfig;

namespace Inspector
{
	using Json = nlohmann::ordered_json;
	bool Match(const std::string& text, const std::string& filter);
	std::string Label(const std::string& key);
	std::string FieldGroup(CO_TYPE type, const std::string& key);
	bool Toggle(const char* label, bool& value, bool mixed);
	bool LayerMask(Json& value, const GameConfig* config, bool mixed = false);
	struct Objects;
	struct Section;

	// A row owns its label, resize handle and ID scope. Controls use the space
	// to the right, including taller editors such as arrays and curves.
	struct Row
	{
		Row(const std::string& label, float& column, bool overridden = false, bool numeric = false, bool stacked = false, bool link = false);
		~Row();
		void Navigate(Objects& view, const Section& part, const std::string& key);
		float drag = 0;
		bool context = false;

	private:
		float left = 0, right = 0;
		bool clicked = false;
	};

	// Dragging applies a delta to each target. Typing assigns an absolute
	// value, even if it equals the first object's previous value.
	bool Number(const std::vector<Json*>& cells, float delta, double min = -1.e30, double max = 1.e30, double step = .02,
		const std::string& unit = {}, bool integer = false, bool slider = false);
	bool Vector(const std::vector<Json*>& values, const std::vector<std::string>& axes, float delta, bool integer = false,
		double minimum = -1.e30, double maximum = 1.e30, double step = .02);
	void Merge(Json& target, const Json& before, const Json& after);
	struct CollectionLengths
	{
		explicit CollectionLengths(const std::vector<Json*>& cells);
		size_t common = 0;
		bool different = false;
	};
	bool ResizeCollection(const std::vector<Json*>& cells, size_t count, const Json& initial);
	bool MoveElement(const std::vector<Json*>& cells, size_t from, size_t to);
} // namespace Inspector
