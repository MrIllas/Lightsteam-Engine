#pragma once
#include <string>

struct ImFont;
namespace Ember { struct Turn; }

class EmberTranscript
{
public:
    ImFont* codeFont = nullptr;
    enum class Action { None, Add, Side };
    struct Selection { Action action = Action::None; std::string text; };

    void Begin();
    void Message(int index, bool user, const std::string& text, const Ember::Turn* reply = nullptr);
    Selection End();
    void Reset();

private:
    int selected = -1;
    size_t anchor = 0, caret = 0;
    bool showActions = false;
    std::string selection;
};
