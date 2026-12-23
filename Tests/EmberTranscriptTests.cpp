#ifdef NDEBUG
#undef NDEBUG
#endif
#include "EmberTranscript.h"
#include "EmberChat.h"
#include <ImGui/imgui_internal.h>
#include <cassert>

void testTranscript()
{
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = {960, 720};
    io.ConfigInputTrickleEventQueue = false;
    io.Fonts->Build();
    std::string copied;
    auto& platform = ImGui::GetPlatformIO();
    platform.Platform_ClipboardUserData = &copied;
    platform.Platform_SetClipboardTextFn = [](ImGuiContext* ctx, const char* text) {
        *static_cast<std::string*>(ctx->PlatformIO.Platform_ClipboardUserData) = text;
    };

    EmberTranscript view;
    Ember::Turn stats;
    assert(stats.summary().empty());
    stats.elapsedMs = 4200;
    assert(stats.summary() == "4s" && !stats.details().contains("tokens"));
    assert(Ember::formatDuration(59) == "59s");
    assert(Ember::formatDuration(60) == "1m 0s");
    assert(Ember::formatDuration(92) == "1m 32s");
    assert(Ember::formatDuration(3599) == "59m 59s");
    assert(Ember::formatDuration(3600) == "1h 0m 0s");
    assert(Ember::formatDuration(3752) == "1h 2m 32s");
    stats.usage = {1024, 260, 12, 8};
    stats.firstTextMs = 500;
    assert(stats.summary() == "4s | 1,284 tokens | 61.9 tok/s");
    assert(stats.details().contains("0.500s") && stats.details().contains("1,024"));
    std::string reply = "**Alpha** `beta`\n\n# Title\n- First\n2. Next\n```cpp\n  return 42;\n```";
    float width = 480;
    auto frame = [&] {
        ImGui::NewFrame();
        ImGui::SetNextWindowPos({0,0});
        ImGui::SetNextWindowSize({width, 640});
        ImGui::Begin("Transcript", nullptr, ImGuiWindowFlags_NoDecoration);
        view.Begin();
        view.Message(0, false, reply, &stats);
        view.Message(1, true, "user **literal**");
        auto result = view.End();
        ImGui::End();
        ImGui::Render();
        assert(ImGui::GetDrawData()->TotalVtxCount > 0);
        return result;
    };
    auto drag = [&](float x1, float x2) {
        io.AddMousePosEvent(x1, 16);
        frame();
        io.AddMouseButtonEvent(0, true);
        frame();
        io.AddMousePosEvent(x2, 16);
        frame();
        io.AddMouseButtonEvent(0, false);
        frame();
    };
    frame();
    for (auto action : {EmberTranscript::Action::Add, EmberTranscript::Action::Side}) {
        const bool toEnd = action == EmberTranscript::Action::Side;
        drag(9, toEnd ? width - 18 : 9 + ImGui::CalcTextSize("Alpha").x);
        auto& popups = ImGui::GetCurrentContext()->OpenPopupStack;
        assert(popups.Size == 1 && popups.back().Window);
        ImGui::ActivateItemByID(popups.back().Window->GetID(
            action == EmberTranscript::Action::Add ? "Add to Chat" : "Ask in Side Chat"));
        auto result = frame();
        assert(result.action == action && result.text == (toEnd ? "Alpha beta" : "Alpha"));
    }
    reply = "```cpp\n  return 42;\n```";
    drag(456, 456);
    assert(copied == "  return 42;");
    width = 38;
    reply = "## \n\t\xC3\xA9 \r\n   -\n```\n  \t abc";
    frame();
    ImGui::DestroyContext();
}
