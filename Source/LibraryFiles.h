#pragma once
#include <set>
#include <string>
#include <vector>

class ProjectFolder;
struct ResourceProperties;

// Editor-only operations on Library items. Roots and the generated Project cache
// never participate in a move. A rename is a move within the same parent.
namespace LibraryFiles
{
	struct Move
	{
		ProjectFolder* parent;
		std::string source;
		ProjectFolder* destination;
		std::string name;

		std::string Target() const;
	};

	bool ValidName(const std::string& name);
	bool Contains(const std::string& root, const std::string& path);
	ProjectFolder* FindFolder(const std::string& path);
	// Append or increase a number, as in "Stone 1", until the name is free in the folder and not reserved.
	std::string UniqueName(const std::string& folder, const std::string& name, bool directory, const std::set<std::string>& reserved);
	std::string Apply(const std::vector<Move>& moves, ResourceProperties& resources);
	// Copies receive new IDs. References inside them still point to the original assets.
	std::string Copy(const std::vector<Move>& copies, ResourceProperties& resources);
	// Find files that were added to a folder or below it outside the Library.
	void Scan(ProjectFolder& folder);
}
