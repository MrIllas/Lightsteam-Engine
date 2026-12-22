#include "JsonDocument.h"
#include "ImGuiColorTextEdit/TextEditor.h"
#include <Nlohmann/json.hpp>
#include <algorithm>
#include <format>

namespace JsonDocument
{
    std::string Validate(const std::string& text, TextEditor* editor)
    {
        if (editor) editor->ClearSquiggles();
        size_t offset = text.find('\0');
        std::string reason = "Unexpected null character";
        if (offset == std::string::npos) {
            try {
                [[maybe_unused]] auto parsed = nlohmann::json::parse(text);
                return {};
            } catch (const nlohmann::json::parse_error& e) {
                offset = std::min(e.byte - 1, text.size());
                reason = e.what();
                const auto detail = reason.find(": ");
                if (detail != std::string::npos) reason.erase(0, detail + 2);
            } catch (const nlohmann::json::exception& e) {
                return e.what();
            }
        }

        // Parser offsets are bytes, while the editor counts UTF-8 code points.
        size_t line = 0, column = 0;
        for (size_t i = 0; i < offset; ++i) {
            if (text[i] == '\n') { ++line; column = 0; }
            else if ((text[i] & 0xc0) != 0x80) ++column;
        }
        auto message = std::format("Line {}, column {}: {}", line + 1, column + 1, reason);
        if (editor) {
            // At EOF there is no glyph to underline. Mark the preceding character.
            if (offset == text.size() || text[offset] == '\n') {
                while (!column && line) column = editor->GetLineCodePoints(--line).size();
                if (column) --column;
            }
            editor->AddSquiggle({line, column}, {line, column + 1}, 1, IM_COL32(255,87,67,255), message);
        }
        return message;
    }

    void Status(const std::string& error)
    {
        if (error.empty()) ImGui::TextColored({.36f,.81f,.5f,1}, "Valid JSON");
        else {
            ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(255,100,82,255));
            ImGui::TextWrapped("Invalid JSON - %s", error.c_str());
            ImGui::PopStyleColor();
        }
    }

    bool Format(TextEditor& editor, bool minify)
    {
        const auto text = editor.GetSectionText({0, 0}, {editor.GetLineCount(), 0});
        if (!Validate(text, &editor).empty()) return false;

        // Only rewrite whitespace. Re-serializing a parsed object could reorder
        // keys, merge duplicate members or round large numbers.
        std::string result;
        size_t depth = 0;
        bool quoted = false;
        char previous = 0;
        for (size_t i = 0; i < text.size(); ++i) {
            const char c = text[i];
            if (quoted) {
                result += c;
                if (c == '\\') result += text[++i];
                else if (c == '"') quoted = false;
                continue;
            }
            if (c == ' ' || c == '\n' || c == '\t' || c == '\r') continue;
            const bool closing = c == ']' || c == '}';
            const bool afterOpen = previous == '[' || previous == '{';
            if (closing) --depth;
            if (!minify) {
                if (previous == ',' || (afterOpen != closing)) {
                    result += '\n';
                    result.append(depth * 4, ' ');
                } else if (previous == ':') result += ' ';
            }
            result += c;
            if (c == '[' || c == '{') ++depth;
            quoted = c == '"';
            previous = c;
        }
        if (result != text) editor.ReplaceAllText(result);
        return true;
    }
}
