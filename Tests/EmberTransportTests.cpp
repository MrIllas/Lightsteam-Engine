#ifdef NDEBUG
#undef NDEBUG
#endif
#define WIN32_LEAN_AND_MEAN
#include "ModuleAI.h"
#include "EmberChat.h"
#include "EmberComposer.h"
#include "Loggs.h"
#include <ImGui/imgui_internal.h>
#include <winsock2.h>
#include <cassert>
#include <chrono>
#pragma comment(lib, "ws2_32.lib")

// Only loopback traffic. Keep control of response timing on the test thread
// so streaming and cancellation are verified while the connection is still open.
void testTransport(const std::filesystem::path& directory)
{
    using namespace std::chrono_literals;
    WSADATA data{};
    assert(WSAStartup(MAKEWORD(2, 2), &data) == 0);
    SOCKET server = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    assert(server != INVALID_SOCKET);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int length = sizeof(address);
    assert(bind(server, reinterpret_cast<sockaddr*>(&address), length) == 0);
    assert(getsockname(server, reinterpret_cast<sockaddr*>(&address), &length) == 0);
    assert(listen(server, 4) == 0);

    nlohmann::json posted;
    auto receive = [&](bool post = false, bool authenticated = false, bool streaming = true) {
        fd_set readable{};
        FD_SET(server, &readable);
        timeval timeout{ 5, 0 };
        assert(select(0, &readable, nullptr, nullptr, &timeout) == 1);
        SOCKET peer = accept(server, nullptr, nullptr);
        assert(peer != INVALID_SOCKET);
        const DWORD ms = 5000;
        assert(setsockopt(peer, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&ms), sizeof(ms)) == 0);
        std::string request;
        for (;;)
        {
            char bytes[2048];
            const int count = recv(peer, bytes, sizeof(bytes), 0);
            assert(count > 0 && request.size() < 16384);
            request.append(bytes, count);
            const auto end = request.find("\r\n\r\n");
            if (end == request.npos) continue;
            assert(request.starts_with(post ? "POST /v1/chat/completions " : "GET /v1/models "));
            if (authenticated) assert(request.contains("Authorization: Bearer test-fixture\r\n"));
            else assert(!request.contains("Authorization:"));
            if (!post) break;
            const auto body = request.substr(end + 4);
            if (!nlohmann::json::accept(body)) continue;
            posted = nlohmann::json::parse(body);
            assert(posted.at("stream") == streaming && posted.at("model") == "fixture");
            if (!streaming) assert(posted.at("response_format").at("type") == "json_schema");
            break;
        }
        return peer;
    };
    auto reply = [](SOCKET peer, std::string_view text, bool close = true) {
        while (!text.empty())
        {
            const int sent = send(peer, text.data(), static_cast<int>(text.size()), 0);
            assert(sent > 0);
            text.remove_prefix(sent);
        }
        if (close) closesocket(peer);
    };

    const auto folder = directory / "loopback";
    std::filesystem::create_directories(folder);
    ModuleAI ai(nullptr, folder);
    assert(ai.Init() && ai.enable(true).empty());
    Ember::Profile draft;
    draft.provider = Ember::Provider::LMStudio;
    draft.name = "Loopback";
    draft.model = "fixture";
    draft.endpoint = "http://127.0.0.1:" + std::to_string(ntohs(address.sin_port));
    assert(ai.save(draft, "", false).empty());
    auto until = [&](const char* stage, const Ember::Job& job, auto ready) {
        const auto limit = std::chrono::steady_clock::now() + 5s;
        do
        {
            ai.Update();
            if (ready()) return;
            std::this_thread::sleep_for(2ms);
        } while (std::chrono::steady_clock::now() < limit);
        fprintf(stderr, "Timed out waiting for %s (%s)\n", stage,
            job && job->done() ? job->result().error.c_str() : "request pending");
        assert(false && "Ember operation timed out");
    };

    auto* logs = Loggs::Instance();
    auto nextLog = logs->Size();
    auto failure = [&](std::string_view action) {
        ai.Update();
        ai.Update();
        assert(logs->Size() == nextLog + 1 && logs->GetType(nextLog) == LOG_TYPE::ERRO);
        std::string entry = logs->GetString(nextLog++);
        assert(entry.contains("[Ember]") && entry.contains(action) && entry.contains("Provider: LM Studio"));
        assert(!entry.contains("test-fixture") && !entry.contains("private") && !entry.contains("sensitive"));
        return entry;
    };
    auto list = ai.test(draft);
    reply(receive(), "HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Type: application/json\r\n\r\n"
        R"({"data":[{"id":"fixture"}]})");
    until("model discovery", list, [&] { return list->done(); });
    assert(list->result().error.empty() && list->result().models.size() == 1 && list->result().models.contains("fixture"));

    // Opening the menu refreshes once, without a click on a model or a chat request.
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = {800, 600};
    io.Fonts->Build();
    EmberComposer composer;
    Ember::Conversation chat;
    auto frame = [&](bool open = false) {
        if (open) ImGui::ActivateItemByID(ImGui::FindWindowByName("Picker")->GetID("##picker"));
        ImGui::NewFrame();
        ImGui::SetNextWindowSize({440, 500});
        ImGui::Begin("Picker");
        ImGui::SetCursorPosY(380);
        assert(composer.Draw(ai, chat, 80, true, false) == EmberComposer::Action::None);
        ImGui::End();
        ImGui::Render();
    };
    frame();
    for (auto name : {"First", "Updated"}) {
        frame(true);
        auto peer = receive();
        frame();
        reply(peer, std::string("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Type: application/json\r\n\r\n")
            + R"({"data":[{"id":"fixture","name":")" + name + R"("}]})");
        until("picker refresh", {}, [&] { frame(); return ai.active()->modelName() == name; });
        auto& popups = ImGui::GetCurrentContext()->OpenPopupStack;
        assert(popups.Size == 1 && popups.back().Window);
        auto* accounts = popups.back().Window->DC.ChildWindows.front();
        const auto model = "##model/" + draft.id + "/fixture";
        ImGui::ActivateItemByID(accounts->GetID(model.c_str()));
        frame();
        assert(popups.empty()); // No effort settings for this local model.
        frame();
    }
    ImGui::DestroyContext();

    auto stalled = ai.test(draft);
    auto blocked = receive();
    auto stream = ai.generate({ .input = "hello" });
    auto peer = receive(true);
    reply(peer, "HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Type: text/event-stream\r\n\r\n"
        "data: {\"choices\":[{\"delta\":{\"content\":\"Part\"}}]}\n\n", false);
    std::string text;
    until("first text", stream, [&] { text += stream->takeText(); return !text.empty(); });
    assert(text == "Part" && !stream->done() && !stalled->done());
    stalled->cancel();
    until("cancellation", stalled, [&] { return stalled->done(); });
    assert(stalled->result().error == "Request cancelled.");
    closesocket(blocked);
    reply(peer, "data: {\"choices\":[{\"delta\":{\"content\":\" two\"},\"finish_reason\":\"stop\"}]}\n\n"
        "data: {\"choices\":[],\"usage\":{\"prompt_tokens\":8,\"completion_tokens\":2}}\n\n"
        "data: [DONE]\n\n");
    until("completion", stream, [&] { return stream->done(); });
    assert(stream->result().error.empty() && stream->result().text == "Part two");
    assert(stream->result().firstTextMs && *stream->result().firstTextMs <= stream->result().elapsedMs);
    assert(stream->takeText() == " two");
    ai.Update();
    assert(logs->Size() == nextLog); // Successful requests and intentional cancellations stay quiet.
    auto usage = ai.usage(draft.provider, draft.model);
    assert(usage.input == 8 && usage.output == 2);

    Ember::Chats chats(ai);
    chats.sync();
    auto& c = chats.current();
    auto finishChat = [&](Ember::Job job) {
        until("chat completion", job, [&] { chats.sync(); return job->done() && !c.job; });
    };
    constexpr auto answer = "HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Type: text/event-stream\r\n\r\n"
        "data: {\"choices\":[{\"delta\":{\"content\":\"Hello\"},\"finish_reason\":\"stop\"}]}\n\n"
        "data: {\"choices\":[],\"usage\":{\"prompt_tokens\":12,\"completion_tokens\":3,\"prompt_cache_hit_tokens\":0}}\n\n"
        "data: [DONE]\n\n";
    c.draft = "First";
    assert(chats.send());
    reply(receive(true), answer);
    finishChat(c.job);
    assert(c.title == "First" && c.turns.back().messages.assistant == "Hello");
    assert(c.tokens == 15 && c.lastContext == 15 && !c.partialUsage);
    const auto& turn = c.turns.back();
    assert(turn.sent && turn.modelName == "Updated" && turn.firstTextMs && turn.usage.cached == 0);
    assert(turn.summary().contains(" | 15 tokens") && turn.details().contains("Cached  0"));
    assert(c.elapsedMs == turn.elapsedMs && !turn.details().contains("Reasoning"));
    const auto system = posted.at("messages").front();
    assert(system.at("role") == "system" && posted.at("messages").size() == 2);
    const auto prompt = system.at("content").get<std::string>();
    assert(prompt.contains("Ember") && prompt.contains("Lightsteam") && !posted.contains("tools"));
    assert(prompt.contains("only see this text conversation") && prompt.contains("cannot inspect the user's project"));

    c.draft = "Second";
    assert(chats.send());
    reply(receive(true), "HTTP/1.1 503 Unavailable\r\nConnection: close\r\n\r\n");
    finishChat(c.job);
    assert(c.turns.back().error == "Generation failed. See Console for details." && c.turns.back().messages.user == "Second");
    const auto failed = failure("Generation failed");
    assert(failed.contains("Model: fixture") && failed.contains("HTTP status: 503") && !failed.contains("Second"));
    const auto sent = posted.at("messages");
    assert(sent.size() == 4 && sent[1].at("role") == "user" && sent[1].at("content") == "First");
    assert(sent[2].at("role") == "assistant" && sent[2].at("content") == "Hello");
    assert(sent[3].at("role") == "user" && sent[3].at("content") == "Second");
    assert(chats.send(true));
    assert(c.turns.back().elapsedMs < 0 && !c.turns.back().usage.total());
    reply(receive(true), answer);
    finishChat(c.job);
    assert(posted.at("messages") == sent && c.turns.size() == 2 && c.turns.back().error.empty());
    assert(c.tokens == 30 && c.lastContext == 15 && c.partialUsage);

    c.draft = "Interrupt";
    assert(chats.send());
    auto partial = c.job;
    auto open = receive(true);
    reply(open, "HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Type: text/event-stream\r\n\r\n"
        "data: {\"choices\":[{\"delta\":{\"content\":\"unfinished\"}}]}\n\n", false);
    until("partial chat reply", partial, [&] { chats.sync(); return c.turns.back().messages.assistant == "unfinished"; });
    chats.stop();
    finishChat(partial);
    ai.Update();
    assert(c.turns.back().error == "Request cancelled." && logs->Size() == nextLog);
    closesocket(open);
    c.draft = "Continue";
    assert(chats.send());
    reply(receive(true), answer);
    finishChat(c.job);
    assert(posted.at("messages").size() == 6 && posted.at("messages").back().at("content") == "Continue");
    assert(!posted.dump().contains("unfinished") && !posted.dump().contains("Interrupt"));

    // A provider error can arrive inside a successful HTTP stream.
    auto rejected = ai.generate({.input = "private prompt"});
    reply(receive(true), "HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Type: text/event-stream\r\n\r\n"
        R"(data: {"type":"error","code":"unsupported_parameter","param":"temperature","message":"private prompt"})" "\n\n");
    until("stream error", rejected, [&] { return rejected->done(); });
    const auto streamed = failure("Generation failed");
    assert(streamed.contains("HTTP status: 200") && streamed.contains("Error code: unsupported_parameter"));
    assert(streamed.contains("Parameter: temperature") && streamed.contains("does not support"));

    auto discovery = ai.discover(draft);
    reply(receive(), "HTTP/1.1 429 Too Many Requests\r\nConnection: close\r\n\r\n"
        R"({"error":{"type":"rate_limit_error","param":"sensitive","message":"private details"}})");
    until("discovery error", discovery, [&] { return discovery->done(); });
    const auto limited = failure("Model discovery failed");
    assert(limited.contains("HTTP status: 429") && limited.contains("Error type: rate_limit_error"));

    auto empty = ai.discover(draft);
    reply(receive(), "HTTP/1.1 200 OK\r\nConnection: close\r\n\r\n" R"({"data":[]})");
    until("empty discovery", empty, [&] { return empty->done(); });
    assert(failure("Model discovery failed").contains("No models returned."));

    draft.stream = false;
    assert(ai.save(draft, {}, false).empty());
    Ember::Request request{.input = "structured response"};
    request.schema = {{"type", "object"}};
    auto structured = ai.generate(request);
    reply(receive(true, false, false), "HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Type: application/json\r\n\r\n"
        R"({"choices":[{"message":{"content":"{\"valid\":true}"},"finish_reason":"stop"}]})");
    until("structured output", structured, [&] { return structured->done(); });
    assert(structured->result().error.empty() && structured->result().structured.at("valid") == true);
    assert(!structured->result().firstTextMs && !structured->result().usage.total());

    auto unauthorized = ai.test(draft, "test-fixture");
    reply(receive(false, true), "HTTP/1.1 401 Unauthorized\r\nConnection: close\r\n\r\ntest-fixture");
    until("authentication error", unauthorized, [&] { return unauthorized->done(); });
    assert(unauthorized->result().error.contains("401") && !unauthorized->result().error.contains("test-fixture"));
    assert(failure("Connection test failed").contains("HTTP status: 401"));

    auto redirect = ai.test(draft);
    reply(receive(), "HTTP/1.1 302 Found\r\nLocation: " + draft.endpoint +
        "/other\r\nConnection: close\r\n\r\nprivate-error-body");
    until("redirect rejection", redirect, [&] { return redirect->done(); });
    assert(redirect->result().error.contains("302") && !redirect->result().error.contains("private-error-body"));
    assert(failure("Connection test failed").contains("HTTP status: 302"));
    draft.timeout = 1;
    auto timed = ai.test(draft);
    auto slow = receive();
    until("request deadline", timed, [&] { return timed->done(); });
    assert(timed->result().error.contains("timed out"));
    assert(failure("Connection test failed").contains("timed out"));
    closesocket(slow);

    auto pending = ai.test(draft);
    auto duringShutdown = receive();
    assert(ai.CleanUp());
    assert(logs->Size() == nextLog);
    assert(pending->done() && pending->result().error == "Request cancelled.");
    closesocket(duringShutdown);
    ModuleAI restored(nullptr, folder);
    assert(restored.Init() && restored.usage(draft.provider, draft.model).input == 44);
    closesocket(server);
    WSACleanup();
}
