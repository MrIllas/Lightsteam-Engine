#ifdef NDEBUG
#undef NDEBUG
#endif
#include "WindowAIChat.h"
#include "GameConfig.h"
#include <cassert>
#include <string_view>

void testChats(const std::filesystem::path& directory)
{
    const auto path = directory / "chats";
    ModuleAI ai(nullptr, path);
    assert(ai.Init());
    Ember::Chats chats(ai);
    chats.current().draft = "Offline draft";
    assert(chats.unavailable() && !chats.send());
    Ember::Profile p;
    p.name = "Local";
    p.provider = Ember::Provider::Ollama;
    p.endpoint = Ember::defaultEndpoint(p.provider);
    p.model = "first";
    assert(ai.save(p, {}, false).empty() && ai.enable(true).empty());
    chats.sync();
    assert(!chats.unavailable() && chats.current().draft.empty());
    const int first = chats.current().id;
    chats.current().draft = "Private draft";
    chats.current().pinned = true;
    chats.current().title = "Keep this title";
    chats.quote("two\nlines", false);
    assert(chats.current().draft == "Private draft\n> two\n> lines\n\n");
    chats.quote("context", true);
    assert(chats.current().id != first && chats.current().draft == "> context\n\n");
    assert(!chats.current().job && chats.current().turns.empty());
    chats.remove(chats.current().id);
    assert(chats.current().id == first && chats.current().pinned);

    auto cloud = Ember::Profile{};
    cloud.name = "Cloud";
    cloud.model = "first";
    assert(ai.save(cloud, {}, false).empty() && ai.select(cloud.id).empty());
    assert(!chats.send()); // The old thread cannot be submitted between profile selection and redraw.
    chats.sync();
    assert(chats.unavailable() && !chats.find(first) && chats.current().draft.empty());
    chats.select(first);
    assert(chats.current().id != first);
    assert(ai.select(p.id).empty());
    chats.sync();
    assert(chats.current().id == first && chats.current().title == "Keep this title");
    p.model = "second";
    assert(ai.save(p, {}, false).empty());
    chats.sync();
    assert(chats.current().draft.empty() && !chats.find(first));
    p.model = "first";
    assert(ai.save(p, {}, false).empty());
    chats.sync();
    assert(chats.current().id == first);
    p.endpoint = "http://localhost:20000";
    assert(ai.save(p, {}, false).empty());
    assert(!chats.send());
    chats.sync();
    assert(chats.current().draft.empty() && !chats.find(first));
    assert(!GameFiles::read(path / "ember.json").contains("Private draft"));
    assert(Ember::Chats(ai).current().draft.empty());

    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = {1024, 800};
    int opened = 0;
    WindowAIChat window(ai, [&] { ++opened; });
    window.Start();
    io.Fonts->Build();
    window.enabled = true;
    auto frame = [&](float width) {
        ImGui::NewFrame();
        ImGui::SetNextWindowPos({0,0});
        ImGui::SetNextWindowSize({width, 586});
        window.Update();
        ImGui::Render();
        assert(ImGui::GetDrawData()->TotalVtxCount > 0);
    };
    auto child = [](std::string_view prefix) -> ImGuiWindow* {
        for (auto* item : ImGui::GetCurrentContext()->Windows)
            if (item->Active && std::string_view(item->Name).starts_with(prefix)) return item;
        return nullptr;
    };
    frame(789);
    frame(789);
    auto* body = child("Ember/Chat_");
    auto* sidebar = child("Ember/Conversations_");
    assert(body && sidebar);
    // Configuration is available from the window options menu.
    auto options = [&] {
        ImGui::NewFrame();
        ImGui::Begin("Ember options");
        window.DrawOptions();
        ImGui::End();
        ImGui::Render();
    };
    options();
    ImGui::ActivateItemByID(ImGui::FindWindowByName("Ember options")->GetID("Configure Ember"));
    options();
    assert(opened == 1);
    frame(789);
    ImGui::ActivateItemByID(sidebar->GetID("+  New chat"));
    frame(789);
    // The sidebar scopes each row's controls with PushID(chat.id).
    const ImGuiID newChatMenu = ImHashStr("##more", 0, sidebar->GetID(2));
    auto& popups = ImGui::GetCurrentContext()->OpenPopupStack;
    auto action = [&](const char* item) {
        frame(789);
        ImGui::ActivateItemByID(newChatMenu);
        frame(789);
        frame(789);
        assert(popups.Size == 1 && popups.back().Window);
        ImGui::ActivateItemByID(popups.back().Window->GetID(item));
        frame(789);
        frame(789);
    };
    action("Pin");
    assert(popups.empty());
    action("Unpin");
    assert(popups.empty());
    action("Rename");
    assert(popups.Size == 1 && popups.back().Window);
    io.AddInputCharactersUTF8(" renamed");
    frame(789);
    ImGui::ActivateItemByID(popups.back().Window->GetID("Rename"));
    frame(789);
    assert(popups.empty());
    action("Delete");
    assert(popups.Size == 1 && popups.back().Window);
    ImGui::ActivateItemByID(popups.back().Window->GetID("Delete"));
    frame(789);
    assert(popups.empty());
    frame(320);
    assert(!child("Ember/Conversations_"));
    ImGui::ActivateItemByID(body->GetID("##sidebar"));
    frame(320);
    frame(320);
    assert(!ImGui::GetCurrentContext()->OpenPopupStack.empty());
    ImGui::DestroyContext();
}
