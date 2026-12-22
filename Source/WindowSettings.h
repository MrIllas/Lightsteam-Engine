#pragma once
#include "Window.h"
#include <functional>
#include <vector>

class WindowSettings : public Window
{
public:
    using Window::Window;
    void Update() final;

protected:
    struct Setting {
        const char* label;
        std::function<void()> draw;
        const char* keywords = "";
        bool fullWidth = false;
    };
    struct Category {
        const char* label;
        std::vector<Setting> settings;
        const char* group = nullptr;
    };
    std::vector<Category> categories;
    static Setting Toggle(const char* label, bool& value, std::function<void()> changed);
    void OpenCategory(const char* label);
    virtual bool DrawStatus() { return true; }
    virtual bool PageEnabled(const Category&) const { return true; }

private:
    void DrawSettings();
    bool Matches(const char* text) const;
    char search[128]{};
    int selected = 0;
    int filtered = -1;
    bool focus = false;
};
