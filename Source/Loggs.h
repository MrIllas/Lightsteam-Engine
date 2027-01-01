#pragma once

#include "Globals.h"

#include <vector>
#include <string>

class Loggs
{
public:
	struct Entry
	{
		std::string text;
		LOG_TYPE type;
		std::string time;
		LOG_SOURCE source;

		bool Matches(const Entry& other) const;
	};

	// Follows the severity in every Ember message, such as "[ERROR] [Ember] Planning failed".
	static constexpr const char* EmberTag = "[Ember] ";

	Loggs();

	static Loggs* Instance();
	static bool HasInstance();

	static void Delete();

	void AddLog(std::string text, LOG_TYPE type, std::string time, LOG_SOURCE source = LOG_SOURCE::ENGINE);
	const Entry& Get(size_t index, bool collapse = false) const;
	size_t Size(bool collapse = false) const;
	int GetCollapseCount(size_t index) const;

private:
	struct Group
	{
		size_t latest;
		int count;
	};

	static bool HasEmberTag(const std::string& text);
	static Loggs* instance;

	std::vector<Entry> entries;
	std::vector<Group> groups;
};
