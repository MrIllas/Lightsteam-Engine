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

    std::string fold(std::string_view text);
    std::vector<std::string> terms(std::string_view query);

    class Manual
    {
    public:
        void load(const std::filesystem::path& directory);
        std::map<std::string, Page> pages;
        std::string resolve(std::string_view from, std::string_view link) const;
        std::string help(std::string_view panel, std::string_view symbol = {}) const;
        std::vector<Hit> search(std::string_view query, bool automatic = false) const;
        std::string context(std::string_view query, std::vector<std::string>& sources, bool automatic) const;
    };
}
