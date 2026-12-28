#pragma once

#include <deque>
#include <string>

class Application;

class LibraryImport
{
	friend void EmberEditorTest(Application&, int);

public:
	void Drop(const std::string& path, const std::string& folder);
	void DrawDialog();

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
