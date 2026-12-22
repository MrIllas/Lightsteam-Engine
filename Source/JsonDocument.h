#pragma once
#include <string>

class TextEditor;

namespace JsonDocument
{
    inline constexpr char EmptyObject[] = "{\n}\n";

    // Empty means valid. If supplied, the editor also gets an inline diagnostic.
    std::string Validate(const std::string& text, TextEditor* editor = nullptr);
    void Status(const std::string& error);
    bool Format(TextEditor& editor, bool minify);
}
