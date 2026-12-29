#pragma once

#include <deque>
#include <string>

class LibraryImport
{
public:
	void Drop(const std::string& path, const std::string& folder);
	void DrawDialog();
	bool Pending() const { return !pending.empty(); }

private:
	enum class Choice
	{
		Skip,
		KeepBoth,
		Replace
	};
	struct Conflict
	{
		std::string source;
		std::string target;
		std::string incomingVersion;
		std::string existingVersion;
	};

	void Resolve(Choice choice);
	std::deque<Conflict> pending;
	std::string error;
};
