#pragma once

#include <string>
#include <string_view>
#include <vector>

class TextEditor;
class ResourceShader;

namespace ShaderAuthoring
{
	struct Suggestion
	{
		std::string text, label;
	};

	struct Definition
	{
		std::string path;
		int line;
	};
	const Definition* FindDefinition(std::string_view word);

	struct Diagnostic
	{
		std::string path, severity, message;
		int line = 1, column = 1;
	};

	std::vector<Suggestion> Complete(std::string_view beforeWord, std::string_view word);
	std::vector<Diagnostic> Diagnostics(const std::string& path, const std::string& problem);
	void Configure(TextEditor& editor);
	void DrawSnippets(TextEditor& editor);
	void DrawApi(std::string& filter);
	void DrawPasses(ResourceShader& resource, bool dirty);
}
