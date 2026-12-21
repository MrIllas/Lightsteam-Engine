#pragma once

#include "ProjectCatalog.h"

#include <future>

struct SDL_Window;
struct ImFont;

class ProjectWindow
{
public:
    explicit ProjectWindow(SDL_Window* window);

    void draw();
    const std::string& openedName() const { return opened; }

private:
    enum class Action { None, Create, Rename, Duplicate, Delete, RemoveMissing };

    void browse(bool importing);
    void handleBrowser();
    void refresh(std::filesystem::path selection = {});
    void selectProject(const std::filesystem::path& directory);
    void edit(const std::filesystem::path& directory);
    void list();
    void row(int index);
    void actions();
    void show(Action action);
    const char* dialogTitle() const;
    void dialog();
    void projectFields();
    void confirm();

    SDL_Window* window;
    ImFont* bold = nullptr;
    std::vector<Projects::Entry> entries;
    bool scrollToSelection = false;
    bool focused = true;
    int selected = -1;
    std::future<std::string> browser;
    std::string opened;
    std::string error;

    Action pending = Action::None;
    std::string name;
    std::string path;
    std::filesystem::path parentFolder;
    bool automaticPath = false;
    bool recycleFolder = false;
};
