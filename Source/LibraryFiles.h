#pragma once
#include <string>
#include <vector>

class ProjectFolder;
struct ResourceProperties;

// Editor-only operations on Assets. The root and the generated Project cache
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
	std::string Apply(const std::vector<Move>& moves, ResourceProperties& resources);
}
