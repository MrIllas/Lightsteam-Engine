#pragma once
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace Docs
{
	struct Section
	{
		std::string heading, anchor, folded;
		size_t offset;
	};
	struct Page
	{
		std::string title, text;
		std::vector<Section> sections;
	};
	struct Hit
	{
		std::string target, label, excerpt;
		int score;
		size_t offset;
	};

	std::string Fold(std::string_view text);
	std::vector<std::string> Terms(std::string_view query);

	class Manual
	{
	public:
		void Load(const std::filesystem::path& directory);
		size_t Version() const { return version; }
		std::map<std::string, Page> pages;
		std::string Resolve(std::string_view from, std::string_view link) const;
		std::string Help(std::string_view panel, std::string_view symbol = {}) const;
		std::vector<Hit> Search(std::string_view query, bool automatic = false) const;
		std::string Context(std::string_view query, std::vector<std::string>& sources, bool automatic) const;

	private:
		size_t version = 0;
	};
}
