#pragma once
#include <filesystem>
#include <string>

// Keeps what Ember made in each practice run and adds it to the user's project when the run ends.
// Practice editors work in copies made before the first run, so no run sees the work of another one.
namespace Ember::PracticeFiles
{
	namespace fs = std::filesystem;
	inline constexpr const char* folder = "Evolve Ember"; // Project root folder. Left out of every practice copy.

	struct Work
	{
		fs::path files; // Written by Keep.
		std::string name; // Inside the practice folder, such as "2026-12-24 21.30.05/Row of posts/Current run 1".
		std::string scope; // Namespace of its scripts. Two runs often create the same class.
	};

	// A run that is ready to move into the project.
	struct Staged
	{
		fs::path files; // Staging folder outside the Library.
		fs::path target;
		std::string notes; // What the user should know.
	};

	// Copies the assets that differ from the original project and the scene that shows them.
	// A bundled task has no original, so everything is copied. Blocks, so call it from a worker thread.
	void Keep(const fs::path& project, const fs::path& original, const std::string& scenePath, const fs::path& target);
	// Copies get new asset IDs and never replace a file of the project. Blocks, so call it from a worker thread.
	Staged Stage(const fs::path& project, const Work& run);
	// Moves the whole run at once, so the editor never sees half of it.
	void Publish(const Staged& run);
}
