#pragma once
#include <filesystem>
#include <string>
#include <vector>

// Keeps what Ember made in each practice run and adds it to the user's project after the last run,
// so no run sees the work of another one. Blocks, so call it from a worker thread.
namespace Ember::PracticeFiles
{
	namespace fs = std::filesystem;
	inline constexpr auto folder = "Assets/Ember Practice"; // Left out of every practice copy.

	struct Work
	{
		fs::path files; // Written by Keep.
		std::string name; // Inside the practice folder, such as "2026-12-24 21.30.05/Row of posts/Current run 1".
		std::string scope; // Namespace of its scripts. Two runs often create the same class.
	};

	// Copies the assets that differ from the original project and the scene that shows them.
	// A bundled task has no original, so everything is copied.
	void Keep(const fs::path& project, const fs::path& original, const std::string& scenePath, const fs::path& target);
	// Copies get new asset IDs and never replace a file of the project. Returns what the user should know.
	std::string Publish(const fs::path& project, const std::vector<Work>& runs);
}
