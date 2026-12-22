#pragma once
#include "Docs.h"
#include "EmberTranscript.h"
#include <set>
#include "Window.h"

namespace pugi { class xml_node; }

class WindowDocs : public Window
{
public:
    WindowDocs();
    void Update() override;
    void Open(const std::string& target);
    void Load(pugi::xml_node node);
    void Save(pugi::xml_node node) const;
    Docs::Manual manual;
    std::function<void(const std::string&,bool)> quote;

private:
    struct Location { std::string page = "index.md"; float scroll = 0; };
    Location current;
    std::vector<Location> back, forward;
    std::set<std::string> expanded;
    std::string query, pending;
    std::vector<Docs::Hit> results;
    EmberTranscript article;
    bool focus = false, restore = true, sidebar = true;
    void Navigate(const std::string& target, size_t offset = std::string::npos);
    void History(std::vector<Location>& from, std::vector<Location>& to);
    void Tree(const std::string& prefix);
    void Contents();
    void Reader(bool compact);
};
