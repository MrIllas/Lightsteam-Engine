#pragma once

#include "Globals.h"

#include <vector>
#include <iostream>


struct Log
{
	std::string log;
	LOG_TYPE type;
	std::string time;
	LOG_SOURCE source = LOG_SOURCE::ENGINE;
};

struct LogCollapse
{
	Log log;
	int count;
};

class Loggs
{
public:
	// Follows the severity in every Ember message, such as "[ERROR] [Ember] Planning failed".
	static constexpr const char* EmberTag = "[Ember] ";

	Loggs() {}

	static Loggs* Instance();
	static bool HasInstance();

	static void Delete();

	const char* GetString(uint i, bool collapse = false) { return collapse ? logCollapse[i].log.log.c_str() : log[i].log.c_str(); }
	LOG_TYPE GetType(uint i, bool collapse = false) { return collapse ? logCollapse[i].log.type : log[i].type; }
	const char* GetTime(uint i, bool collapse = false) { return collapse ? logCollapse[i].log.time.c_str() : log[i].time.c_str(); }
	LOG_SOURCE GetSource(uint i, bool collapse = false) { return collapse ? logCollapse[i].log.source : log[i].source; }
	bool IsEmber(uint i, bool collapse = false) { return GetSource(i, collapse) == LOG_SOURCE::EMBER; }
	void AddLog(std::string ss, LOG_TYPE tt, std::string time, LOG_SOURCE source = LOG_SOURCE::ENGINE);
	uint Size(bool collapse = false) { return collapse ? logCollapse.size() : log.size(); }
	int GetCollapseCount(uint i) { return logCollapse[i].count; }

private:
	static bool HasEmberTag(const std::string& text);
	void AddLogCollapse(Log log);

private:
	std::vector<Log> log;
	std::vector<LogCollapse> logCollapse;

	static Loggs* instance;
};