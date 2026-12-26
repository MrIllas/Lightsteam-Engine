#pragma once
#include "ComponentUI.h"
#include <map>

namespace UI
{
	struct Rule
	{
		std::vector<std::string> path;
		Json fields;
		int priority = 0;
		int minWidth = 0, maxWidth = 100000;
	};
	struct Sheet
	{
		std::string id;
		std::vector<Rule> rules;
		std::map<std::string, std::string> variables;
		std::vector<std::string> imports;
	};
	struct Declaration
	{
		std::string selector, property;
		size_t offset, length;
	};
	Sheet Parse(const std::string& source, std::vector<Declaration>* declarations = nullptr);
	std::string AssetText(const std::string& id);
	class Styles
	{
	public:
		std::string Edit(const std::string& id, const std::string& text);
		Json Resolve(GameObject* node, const std::vector<std::string>& sources, int width, std::string_view state);
		std::map<std::string, Sheet> sheets;
		void Animate(GameObject* node, Json& values, std::string_view state, float fade);
		void ResetPlayback();
		void Invalidate(const std::string& id);
		static void Override(ComponentUI& component, const Json& patch, bool reset = false);

	private:
		struct Playback
		{
			std::string id, state;
			double begin = 0, transition = 0;
			Json previous, current;
		};
		std::map<std::string, Playback> playing;
		std::map<std::string, Json> animations;
		std::map<std::string, std::string> imports; // UUIDs by the name in the import rule.
		uint64_t revision = 0;
		const std::string& FindImport(const std::string& name);
		void Collect(const std::string& id, std::vector<const Sheet*>& list, std::vector<std::string>& visited);
	};
} // namespace UI
