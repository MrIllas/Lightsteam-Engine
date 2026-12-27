#pragma once
#include <stdexcept>
#include <string>
#include <vector>

// Keep the attempted dependencies separate from the last working shader.
// Fixing a newly added (or previously missing) include should retry the edit.
struct ShaderProblem : std::runtime_error
{
	using std::runtime_error::runtime_error;
	std::vector<std::string> includes;
};
