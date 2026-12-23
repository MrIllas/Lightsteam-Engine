#ifdef NDEBUG
#undef NDEBUG
#endif
#define WIN32_LEAN_AND_MEAN
#include "ModuleAI.h"
#include "EmberChat.h"
#include "EmberGuidance.h"
#include "Docs.h"
#include "EmberMedia.h"
#include "GameConfig.h"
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
    std::string multipart;
    auto receive = [&](bool post = false, bool authenticated = false, bool streaming = true, const char* route=nullptr) {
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
            assert(count > 0 && request.size() < 65536);
            request.append(bytes, count);
            const auto end = request.find("\r\n\r\n");
            if (end == request.npos) continue;
            assert(request.starts_with(route ? route : post ? "POST /v1/chat/completions " : "GET /v1/models "));
            if (authenticated) assert(request.contains("Authorization: Bearer test-fixture\r\n"));
            else assert(!request.contains("Authorization:"));
            if (!post) break;
            const auto body = request.substr(end + 4);
            if (request.contains("multipart/form-data; boundary=")) {
                if (!body.ends_with("--\r\n")) continue;
                multipart=body;
                break;
            }
            if (!nlohmann::json::accept(body)) continue;
            posted = nlohmann::json::parse(body);
            if (route) break;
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
    auto studio = draft;
    studio.provider = Ember::Provider::Unsloth;
    assert(Ember::defaultEndpoint(studio.provider) == "http://127.0.0.1:8888");
    auto catalog = ai.test(studio, "test-fixture");
    reply(receive(false, true), "HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Type: application/json\r\n\r\n"
        R"({"data":[{"id":"local:Q4","context_length":8192,"max_context_length":32768},)"
        R"({"id":"cached","max_context_length":16384},{"id":"voice","task":"text-to-speech"}]})");
    until("Unsloth discovery", catalog, [&] { return catalog->done(); });
    const auto& available = catalog->result().models;
    assert(available.size() == 2 && available.at("local:Q4").contextWindow == 8192);
    assert(available.at("cached").contextWindow == 16384);
    assert(ai.save(studio, {}, false).empty());
    auto completion = ai.generate({ .input = "hello" });
    reply(receive(true), "HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Type: text/event-stream\r\n\r\n"
        "data: {\"choices\":[{\"delta\":{\"content\":\"Hello\"},\"finish_reason\":\"stop\"}]}\n\ndata: [DONE]\n\n");
    until("Unsloth streaming", completion, [&] { return completion->done(); });
    assert(completion->result().error.empty() && completion->result().text == "Hello");
    assert(ai.save(draft, {}, false).empty());
    puts("Unsloth authenticated discovery and keyless streaming passed");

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
    Docs::Manual manual;
    const auto docsPath = directory / "Docs" / "Nested";
    std::filesystem::create_directories(docsPath);
    GameFiles::write(docsPath/"First.md", "# First\n\nBundled manual excerpt.\n");
    GameFiles::write(docsPath/"Second.txt", "Never include this file.");
    manual.load(docsPath.parent_path());
    assert(manual.pages.size()==1 && manual.resolve("", "Nested/First.md")=="Nested/First.md");
    assert(manual.resolve("Nested/First.md","../../First.md").empty());
    chats.manual = &manual;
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
    assert(posted.at("messages").back().dump().contains("Bundled manual excerpt"));
    assert(c.turns.back().docs == std::vector<std::string>{"Nested/First.md"});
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
    assert(prompt.contains(Ember::engineGuide));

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

    using namespace Ember::Access;
    using J = Ember::Json;
    assert(restored.permissions() == defaults && !(defaults & (Configuration | Project | Chat | About)));
    assert(Ember::preflight("How do I write a script?") == 0);
    assert(Ember::preflight("Ember, close the Console") == Console);
    assert(Ember::preflight("Open Project Settings") == Project);
    assert(Ember::preflight("Show Help") == About);
    assert(Ember::preflight("Change the editor theme") == Configuration);
    draft.timeout = 20;
    draft.stream = true;
    assert(ai.save(draft, {}, false).empty());
    assert(ai.setPermissions(defaults & ~Code).empty());
    Ember::Chats tasks(ai);
    auto& live = tasks.current();
    int actions = 0;
    tasks.editor.execute = [&](const Ember::Step& step) -> J {
        ++actions;
        if (step.action == "inspect") throw std::runtime_error("Missing object");
        if (step.action == "logs") return "Authorization: Bearer test-fixture";
        return "ok";
    };
    auto plan = [&](J steps, J windows) {
        auto socket = receive(true);
        assert(posted.at("tools").at(0).at("function").at("name") == "engine_plan");
        assert(posted.at("messages").front().at("content").get<std::string>().contains(Ember::engineGuide));
        J args = {{"windows", windows}, {"steps", steps}, {"follow_up", false}};
        J call = {{"index",0},{"id","op1"},{"function",{{"name","engine_plan"},{"arguments",args.dump()}}}};
        J delta = {{"tool_calls",J::array({call})}};
        J chunk = {{"choices",J::array({{{"delta",delta},{"finish_reason","tool_calls"}}})}};
        reply(socket, "HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Type: text/event-stream\r\n\r\ndata: " +
            chunk.dump() + "\n\ndata: [DONE]\n\n");
        auto job = live.job;
        until("editor plan", job, [&] { tasks.sync(); return !live.job; });
    };
    auto sendTask = [&](const char* prompt) {
        live.draft = prompt;
        assert(tasks.send());
    };
    auto create = J{{"action","create_object"},{"args",{{"name","Cube"}}}};
    auto remove = J{{"action","delete_object"},{"args",{{"object","Cube"}}}};
    auto show = J{{"action","window"},{"args",{{"window","Code Editor"},{"open",true}}}};
    sendTask("Import a model and make it rotate with a script");
    tasks.sync();
    assert(!live.busy() && live.turns.back().plan.blocked == Code && logs->Size() == nextLog + 1);
    assert(live.turns.back().error.contains("Missing   Code Editor") && live.turns.back().error.contains("Allowed   Library"));
    assert(live.turns.back().plan.required == (Library | Scene | Hierarchy | Inspector | Code));
    assert(!live.tokens && !live.job);
    tasks.grant(false);
    plan(J::array({show}), J::array());
    assert(live.busy() && !actions);
    tasks.sync();
    assert(!live.busy() && actions == 1 && !(ai.permissions() & Code));
    sendTask("Open the Code Editor");
    assert(!live.busy() && live.turns.back().plan.blocked == Code);
    tasks.dismiss();
    assert(!live.turns.back().plan.blocked);

    sendTask("Do the first task");
    plan({create, {{"action","move_asset"},{"args",{{"path","Assets/X.LSS"},{"to","Assets/Y.LSS"}}}}}, J::array());
    assert(!live.busy() && live.turns.back().plan.blocked == Code && actions == 1);
    tasks.dismiss();
    sendTask("Do the next task");
    plan({create,show}, J::array());
    assert(!live.busy() && actions == 1);
    tasks.grant(true);
    ModuleAI persisted(nullptr, folder);
    assert(persisted.Init() && persisted.permissions() == defaults);
    tasks.sync();
    assert(actions == 2);
    assert(ai.setPermissions(defaults & ~Code).empty());
    tasks.sync();
    assert(!live.busy() && actions == 2 && live.turns.back().error.contains("Completed steps"));
    tasks.grant(false);
    tasks.sync();
    assert(!live.busy() && actions == 3);

    sendTask("Continue");
    plan(J::array({create}), J::array({"About"}));
    assert(!live.busy() && live.turns.back().plan.blocked == About && actions == 3);
    tasks.dismiss();
    for (bool allow : {false,true}) {
        sendTask("Delete the cube");
        plan(J::array({remove}), J::array());
        tasks.sync();
        assert(live.turns.back().plan.steps.front().state == Ember::Step::Waiting && actions == 3);
        tasks.approve(allow);
        tasks.sync();
        assert(!live.busy() && actions == (allow ? 4 : 3));
    }
    sendTask("Check this");
    for (int i = 0; i < 3; ++i) {
        plan({{{"action","inspect"},{"args",{{"object","missing"}}}},create}, J::array());
        tasks.sync();
        assert(actions == 5 + i && live.busy() == (i != 2));
    }
    assert(live.turns.back().error.contains("three failed attempts"));
    sendTask("Read logs");
    plan(J::array({{{"action","logs"},{"args",J::object()}}}), J::array());
    tasks.sync();
    assert(live.turns.back().plan.steps.front().result.contains("withheld"));
    auto logsJob=live.job; // Reading logs requests a follow-up with the results.
    reply(receive(true),answer);
    until("log follow-up",logsJob,[&]{ tasks.sync(); return !live.busy(); });
    sendTask("Continue");
    plan({create, {{"action","set_permissions"},{"args",J::object()}}}, J::array());
    assert(!live.busy() && live.turns.back().error.contains("invalid editor plan") && actions == 8);
    tasks.manual = &manual;
    sendTask("Explain the manual");
    plan(J::array({{{"action","search_docs"},{"args",{{"query","First"}}}}}), J::array());
    tasks.sync();
    assert(live.job && !live.turns.back().plan.required && actions==8);
    auto docsReply = receive(true);
    assert(posted.at("messages").back().dump().contains("Bundled manual excerpt"));
    reply(docsReply, answer);
    until("manual follow-up",live.job,[&]{ tasks.sync(); return !live.job; });
    assert(live.turns.back().docs==std::vector<std::string>{"Nested/First.md"});

    // Switching during a request lets it finish and hands the next request to the new model.
    const int conversation=live.id;
    const auto turnCount=live.turns.size();
    const auto original=ai.active()->modelName();
    sendTask("Check the manual again");
    auto replacement=draft;
    replacement.model="replacement";
    assert(ai.save(replacement,{},false).empty());
    plan(J::array({{{"action","search_docs"},{"args",{{"query","First"}}}}}), J::array());
    assert(live.busy() && live.turns.back().modelName==original);
    tasks.sync();
    assert(live.job && tasks.current().id==conversation && live.turns.size()==turnCount+1);
    auto handover=receive(true,false,true,"POST /v1/chat/completions ");
    assert(posted.at("model")=="replacement" && posted.dump().contains("Explain the manual"));
    reply(handover,answer);
    until("model handover",live.job,[&]{ tasks.sync(); return !live.job; });
    assert(live.turns.back().error.empty() && live.turns.back().messages.assistant=="Hello");
    assert(live.turns.back().modelName=="replacement");
    assert(ai.save(draft,{},false).empty());
    sendTask("Open the Console");
    auto active = live.job;
    auto running = receive(true);
    assert(ai.setPermissions(defaults & ~Console).empty());
    tasks.sync();
    assert(!live.busy() && live.turns.back().plan.blocked == Console);
    until("revoked active request", active, [&] { return active->done(); });
    assert(active->result().error == "Request cancelled.");
    closesocket(running);
    auto projectRoot=directory/"image-chat";
    std::filesystem::create_directories(projectRoot);
    tasks.openVault(projectRoot);
    Ember::ImageOptions options;
    options.profile=draft.id;
    options.model="fixture-image";
    assert(ai.setImages(options).empty());
    auto bytes=Ember::Picture{2,2,std::vector<unsigned char>(16,255)}.png();
    auto resultImage=[&](bool comfy) {
        options.comfy=comfy;
        assert(ai.setImages(options).empty());
        sendTask("Generate an image of a cube");
        tasks.sync();
        assert(!live.job && live.turns.back().plan.steps.front().state==Ember::Step::Waiting);
        tasks.approve(true);
        tasks.sync();
        auto job=live.job;
        assert(job);
        const std::string header="HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Type: application/json\r\n\r\n";
        if (comfy) {
            reply(receive(true,false,false,"POST /prompt "),header+R"({"prompt_id":"fa4e"})");
            assert(posted.at("prompt").at("1").at("inputs").at("ckpt_name")=="fixture-image");
            reply(receive(false,false,false,"GET /history/fa4e "),header+
                R"({"fa4e":{"outputs":{"7":{"images":[{"filename":"Ember_01.png"}]}}}})");
            reply(receive(false,false,false,"GET /view?type=output&filename=Ember_01.png "),header+bytes);
        } else {
            reply(receive(true,false,false,"POST /v1/images/generations "),header+
                J{{"data",J::array({{{"b64_json",Ember::base64(bytes)}}})}}.dump());
            assert(posted.at("model")=="fixture-image" && !posted.contains("messages"));
        }
        until("image generation",job,[&] { tasks.sync(); return !live.busy(); });
        auto& turn=live.turns.back();
        assert(turn.error.empty() && turn.generated.size()==1);
        auto& file=tasks.vault.byId(turn.generated.front());
        assert(GameFiles::read(tasks.vault.path(file))==bytes && file.version==(comfy?2:1));
    };
    resultImage(false);
    resultImage(true);
    auto reference=live.turns.back().generated.front();
    for (bool comfy:{false,true}) {
        options.comfy=comfy;
        assert(ai.setImages(options).empty());
        live.attached={reference};
        sendTask("Edit this image to have a green background");
        tasks.sync();
        assert(!live.job && live.turns.back().plan.steps.front().state==Ember::Step::Waiting);
        tasks.approve(true);
        tasks.sync();
        auto job=live.job;
        assert(job && live.turns.back().plan.steps.front().state==Ember::Step::Approved);
        const std::string header="HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Type: application/json\r\n\r\n";
        if (comfy) {
            reply(receive(true,false,false,"POST /upload/image "),header+R"({"name":"reference.png"})");
            assert(multipart.contains("name=\"image\""));
            reply(receive(true,false,false,"POST /prompt "),header+R"({"prompt_id":"fe12"})");
            assert(posted.at("prompt").at("8").at("inputs").at("image")=="reference.png");
            reply(receive(false,false,false,"GET /history/fe12 "),header+
                R"({"fe12":{"outputs":{"7":{"images":[{"filename":"Ember_02.png"}]}}}})");
            reply(receive(false,false,false,"GET /view?type=output&filename=Ember_02.png "),header+bytes);
        } else {
            reply(receive(true,false,false,"POST /v1/images/edits "),header+
                J{{"data",J::array({{{"b64_json",Ember::base64(bytes)}}})}}.dump());
            assert(multipart.contains("name=\"image[]\"") && multipart.contains("green background"));
        }
        assert(multipart.contains("Content-Type: image/png") && multipart.contains(bytes));
        until("image editing",job,[&]{tasks.sync(); return !live.busy();});
        assert(live.turns.back().generated.size()==1 && live.turns.back().plan.steps.front().state==Ember::Step::Done);
    }
    assert(ai.setPermissions(defaults & ~Code).empty());
    sendTask("Write me a rotation script");
    assert(live.job);
    plan(J::array({{{"action","deliver_file"},{"args",{{"name","Rotate.cs"},{"text","// rotation"}}}}}),J::array());
    tasks.sync();
    assert(!live.busy() && live.turns.back().generated.size()==1 && actions==8);
    sendTask("Generate an image of a sphere");
    tasks.sync();
    tasks.approve(false);
    tasks.sync();
    assert(!live.busy() && !live.job && !live.turns.back().error.empty());
    options.comfy=false;
    assert(ai.setImages(options).empty());
    sendTask("Generate an image of a sign");
    tasks.sync();
    tasks.approve(true);
    tasks.sync();
    auto failedImage=live.job;
    reply(receive(true,false,false,"POST /v1/images/generations "),
        "HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Type: application/json\r\n\r\n{\"data\":[]}");
    until("missing image",failedImage,[&]{tasks.sync();return !live.busy();});
    tasks.sync();
    assert(!live.job && !live.turns.back().error.empty() && live.turns.back().plan.steps.front().state==Ember::Step::Failed);
    auto privateFile=tasks.vault.store("private.md","unsent draft content",false).id;
    sendTask("Check a reference");
    live.attached={privateFile};
    plan(J::array({{{"action","read_attachment"},{"args",{{"id",privateFile}}}}}),J::array());
    tasks.sync();
    assert(!live.busy() && !live.turns.back().error.empty() && !posted.dump().contains("unsent draft content"));
    auto attachment=tasks.vault.store("notes.md","attached content",false).id;
    live.attached={attachment};
    sendTask("");
    plan(J::array({{{"action","deliver_file"},{"args",{{"name","Chat.cs"},{"text","// sample"}}}}}),J::array());
    assert(posted.dump().contains("attached content"));
    tasks.sync();
    assert(!live.busy() && live.turns.back().generated.size()==1);
    auto generated=live.turns.back().generated.front();
    assert(GameFiles::read(tasks.vault.path(tasks.vault.byId(generated)))=="// sample");
    sendTask("Another question");
    reply(receive(true),answer);
    assert(!posted.dump().contains("attached content"));
    auto last=live.job;
    until("completed chat with Vault",last,[&]{tasks.sync();return !live.busy();});
    live.turns.clear();
    int captures=0;
    tasks.editor.capture=[&](int owner,Ember::Step& step,Ember::Permissions allowed,Ember::Picture& image) {
        assert(owner==live.id && (allowed&step.needs)==step.needs);
        ++captures;
        image={2,1,{255,0,0,255,0,0,255,255}};
        return true;
    };
    assert(ai.setPermissions(defaults & ~Code).empty());
    sendTask("Take screenshots of the Scene and Code Editor windows.");
    tasks.sync();
    assert(!captures && !live.job && live.turns.back().plan.blocked==Code);
    tasks.grant(false);
    tasks.sync();
    tasks.sync();
    assert(!live.busy() && captures==2 && live.turns.back().generated.size()==2);
    auto codeShot=live.turns.back().generated.back();
    assert(tasks.vault.byId(codeShot).needs()==Code);
    Ember::Chats reopened(ai);
    reopened.openVault(projectRoot);
    assert(reopened.vault.byId(codeShot).needs()==Code);
    assert(reopened.vault.restore(reopened.vault.byId(codeShot)).needs()==Code);
    live.attached={codeShot};
    sendTask("Review this");
    assert(live.turns.back().plan.blocked==Code && !live.job);
    tasks.dismiss();
    sendTask("Visually inspect the Scene");
    assert(live.turns.back().error.contains("image input") && !live.job);
    draft.inputOverrides[draft.model]=Ember::Vision;
    assert(ai.save(draft,{},false).empty());
    J shot={{"action","screenshot"},{"args",{{"window","Scene"},{"crop",{1,0,1,1}}}}};
    J restricted={{"action","screenshot"},{"args",{{"window","Code Editor"}}}};
    sendTask("Inspect the result");
    plan(J::array({create,shot,restricted}),J::array());
    assert(!live.busy() && !live.job && !live.turns.back().error.empty() && captures==2 && actions==8);
    tasks.dismiss();
    sendTask("Check the rendered output");
    plan(J::array({shot}),J::array());
    auto count=tasks.vault.files.size();
    tasks.sync();
    auto visual=live.job;
    assert(visual && captures==3 && live.turns.back().screenshots.empty());
    reply(receive(true),answer);
    auto uri=posted.at("messages").back().at("content").at(1).at("image_url").at("url").get<std::string>();
    auto uploaded=Ember::unbase64(uri.substr(uri.find(',')+1));
    auto crop=Ember::decode(uploaded);
    assert(crop.width==1 && crop.height==1 && crop.rgba[0]==0 && crop.rgba[2]==255);
    until("visual follow-up",visual,[&]{tasks.sync();return !live.busy();});
    assert(tasks.saveVault() && !GameFiles::read(tasks.vault.root/"vault.json").contains(Ember::base64(uploaded)));
    assert(tasks.vault.files.size()==count && live.turns.back().generated.empty());
    assert(ai.setPermissions(defaults & ~Scene).empty());
    sendTask("show me the screenshot");
    tasks.sync();
    assert(!live.job && captures==3 && live.turns.back().plan.blocked==Scene && tasks.vault.files.size()==count);
    tasks.grant(false);
    tasks.sync();
    assert(!live.busy() && live.turns.back().generated.size()==1 && captures==3);
    auto replay=live.turns.back().generated;
    auto& savedShot=tasks.vault.byId(replay.front());
    assert(savedShot.sourceWindows==Scene && GameFiles::read(tasks.vault.path(savedShot))==uploaded);
    assert(ai.setPermissions(defaults & ~Code).empty());
    sendTask("show me the screenshot");
    tasks.sync();
    assert(!live.busy() && captures==3 && live.turns.back().generated==replay && tasks.vault.files.size()==count+1);
    sendTask("Check again");
    plan(J::array({shot,shot,create}),J::array());
    tasks.sync();
    tasks.sync();
    tasks.sync();
    auto duplicate=live.job;
    assert(duplicate && actions==9 && live.turns.back().error.empty() && live.turns.back().plan.steps[1].result.contains("Unchanged"));
    reply(receive(true),answer);
    assert(posted.at("messages").back().at("content").size()==2);
    until("duplicate screenshot",duplicate,[&]{tasks.sync();return !live.busy();});
    sendTask("Check another frame");
    plan(J::array({shot}),J::array());
    assert(ai.setPermissions(defaults & ~Scene).empty());
    tasks.sync();
    assert(!live.busy() && captures==5 && live.turns.back().plan.blocked==Scene);
    tasks.dismiss();
    assert(ai.setPermissions(defaults).empty());
    sendTask("Take a screenshot of Scene and describe the result");
    plan(J::array({shot}),J::array());
    tasks.sync();
    auto described=live.job;
    assert(described && live.turns.back().generated==replay && captures==6);
    plan(J::array({shot}),J::array());
    tasks.sync();
    assert(!live.busy() && captures==7 && live.turns.back().generated==replay && live.turns.back().error.empty());
    assert(live.turns.back().messages.assistant.contains("unchanged"));
    assert(Ember::sensitiveText("Authorization: Bearer secret"));

    auto root = directory/"checklist";
    std::filesystem::create_directories(root);
    Ember::Chats goals(ai);
    goals.openVault(root);
    goals.editor.execute = tasks.editor.execute;
    assert(!ai.automaticCompilation() && ai.setAutomaticCompilation(true).empty());
    assert(ai.requestLimit()==100 && !ai.requestsLeft(100));
    assert(ai.setRequestLimit(0).empty() && ai.requestsLeft(100000));
    ModuleAI unlimitedSettings(nullptr,folder);
    assert(unlimitedSettings.Init() && unlimitedSettings.requestLimit()==0);
    assert(Ember::requestCount(5,0)=="5" && Ember::requestCount(5,100)=="5/100");
    assert(ai.setRequestLimit(2).empty() && ai.requestsLeft(1) && !ai.requestsLeft(2));
    ModuleAI savedSettings(nullptr,folder);
    assert(savedSettings.Init() && savedSettings.automaticCompilation() && savedSettings.requestLimit()==2);
    auto& goal = goals.current();
    goal.draft="Design and build a courtyard";
    assert(goals.send());
    J work = {{"label","Build"},{"status","working"}};
    J review = {{"label","Review"},{"status","pending"}};
    J update = {{"title","Courtyard"},{"items",J::array({work,review})},{"next","continue"},
        {"message","Building the scene."},{"notes","Use a brick floor."}};
    auto progress = [&](Ember::Chats& chats, const J& data, J steps={}) {
        auto socket = receive(true);
        assert(posted.at("tools").at(1).at("function").at("name")=="task_checklist");
        J calls = J::array();
        auto add = [&](const char* name, const J& args) {
            calls.push_back({{"index",calls.size()},{"id","op"+std::to_string(calls.size())},
                             {"function",{{"name",name},{"arguments",args.dump()}}}});
        };
        if (!data.is_null()) add("task_checklist",data);
        if (!steps.empty()) add("engine_plan",{{"steps",steps},{"windows",J::array()},{"follow_up",false}});
        J chunk={{"choices",J::array({{{"delta",{{"tool_calls",calls}}},{"finish_reason","tool_calls"}}})}};
        reply(socket,"HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Type: text/event-stream\r\n\r\ndata: "+
            chunk.dump()+"\n\ndata: {\"choices\":[],\"usage\":{\"prompt_tokens\":8,\"completion_tokens\":2}}\n\ndata: [DONE]\n\n");
        auto job=chats.current().job;
        until("checklist",job,[&]{chats.sync(); return chats.current().job!=job;});
    };
    progress(goals,update,J::array({create}));
    assert(goal.task && goal.busy() && goal.task->runRequests==1 && !goal.job);
    goals.sync();
    assert(goal.job && actions==10);
    work["status"]="done";
    work["evidence"]="Created Cube";
    work["result"]=1;
    review["status"]="working";
    update["items"]=J::array({work,review});
    update["message"]="Checking dimensions.";
    progress(goals,update);
    assert(posted.dump().contains("Editor results so far"));
    assert(!goal.busy() && goal.task->state==Ember::Checklist::Paused && goal.task->done()==1);
    assert(goal.task->requests==2 && goal.task->tokens==20 && goal.turns.size()==1);
    assert(goal.turns.back().progress.contains("Checking dimensions"));
    Ember::Chats continued(ai);
    continued.editor.execute=tasks.editor.execute;
    continued.openVault(root);
    auto& restoredGoal=continued.current();
    assert(restoredGoal.task && !restoredGoal.busy() && restoredGoal.task->done()==1);
    continued.resume();
    assert(restoredGoal.job && restoredGoal.task->runRequests==1 && restoredGoal.turns.back().messages.user.empty());
    restoredGoal.draft="Use limestone instead";
    assert(continued.send());
    progress(continued,nullptr,J::array({remove}));
    assert(restoredGoal.job && actions==10 && restoredGoal.turns.back().messages.user=="Use limestone instead");
    update["next"]="ask";
    update["message"]="How large?";
    progress(continued,update);
    assert(posted.dump().contains("Use limestone instead") && posted.dump().contains("brick floor"));
    assert(!restoredGoal.busy() && restoredGoal.waiting());
    restoredGoal.draft="12 m";
    assert(continued.send() && !restoredGoal.job && restoredGoal.task->state==Ember::Checklist::Paused);
    continued.resume();
    review["status"]="done";
    review["evidence"]="Compared requested size with the design";
    update["items"]=J::array({work,review});
    update["next"]="finish";
    update["message"]="Verified the dimensions.";
    progress(continued,update);
    assert(posted.dump().contains("12 m"));
    assert(!restoredGoal.busy() && !restoredGoal.task && restoredGoal.turns.back().archived);
    const auto& card=*restoredGoal.turns.back().archived;
    assert(card.done()==2 && card.requests==5 && card.tokens==50 && !card.partial && actions==10);
    Ember::Chats history(ai);
    history.openVault(root);
    assert(!history.current().task && history.current().turns.back().archived->done()==2);
    restoredGoal.draft="Plan a marketplace";
    assert(continued.send());
    update["next"]="continue";
    update["items"]=J::array({J{{"label","Market"},{"status","working"}}});
    progress(continued,update);
    auto pausedJob=restoredGoal.job;
    auto pausedSocket=receive(true);
    continued.stop();
    until("stop checklist",pausedJob,[&]{return pausedJob->done();});
    closesocket(pausedSocket);
    assert(restoredGoal.task->state==Ember::Checklist::Paused && !restoredGoal.busy());
    continued.cancelTask();
    assert(!restoredGoal.task && restoredGoal.turns.back().archived->state==Ember::Checklist::Cancelled);
    assert(ai.setRequestLimit(6).empty());
    continued.create();
    continued.current().draft="Build and check a market";
    assert(continued.send());
    progress(continued,update,J::array({create}));
    continued.sync();
    assert(continued.current().job && actions==11);
    update["items"][0]["status"]="done";
    update["items"][0]["evidence"]="Checked the new object";
    update["next"]="finish";
    progress(continued,update);
    assert(continued.current().task && continued.current().job && !continued.current().task->done());
    update["items"][0]["result"]=1;
    progress(continued,update);
    assert(posted.dump().contains("Checklist update rejected"));
    assert(!continued.current().task && continued.current().turns.back().archived->done()==1);
    continued.current().draft="Inspect the market and design a sign";
    assert(continued.send());
    J market={{"label","Inspect market"},{"status","working"}};
    J sign={{"label","Sign"},{"status","pending"}};
    update["items"]=J::array({market,sign});
    update["next"]="continue";
    progress(continued,update,J::array({J{{"action","inspect"},{"args",{{"object","missing"}}}}}));
    continued.sync();
    assert(continued.current().job && continued.current().task->items.front().status=="blocked");
    market["status"]="blocked";
    market["evidence"]="No such object";
    sign["status"]="done";
    sign["evidence"]="Outlined the sign design in chat";
    update["items"]=J::array({market,sign});
    update["next"]="ask";
    update["message"]="The sign uses carved oak. Which object should I inspect?";
    progress(continued,update);
    assert(continued.current().waiting() && continued.current().task->done()==1);
    assert(posted.dump().contains("Missing object"));
    continued.cancelTask();
    puts("Checklist execution, steering, limits, recovery and archive passed");

    auto rules=directory/"skill-defaults";
    GameFiles::write(rules/"manual/SKILL.md","---\nname: manual\ndescription: Manual fixture\n---\nUnique manual rule");
    GameFiles::write(rules/"automatic/SKILL.md","---\nname: automatic\ndescription: Automatic fixture\n---\nUnique automatic rule");
    GameFiles::write(rules/"automatic/templates/guide.md","Unique template");
    GameFiles::write(rules/"automatic/assets/pixel.png",Ember::Picture{1,1,{255,0,0,255}}.png());
    ai.skills.open(directory/"skill-user",rules);
    ai.skills.entries.at("automatic").automatic=true;
    ai.skills.save();
    ai.skills.setProject(root);
    ai.skills.saveProject("","Unique project rule");
    live.turns.clear();
    sendTask("$manual Parent private history");
    J load={{"action","load_skill"},{"args",{{"name","automatic"}}}};
    plan(J::array({load}),J::array());
    assert(posted.dump().contains("Unique manual rule") && posted.dump().contains("Unique project rule"));
    assert(posted.dump().contains("Automatic fixture") && !posted.dump().contains("Unique automatic rule"));
    tasks.sync();
    J resource={{"action","skill_file"},{"args",{{"name","automatic"},{"path","templates/guide.md"}}}};
    J skillImage={{"action","skill_file"},{"args",{{"name","automatic"},{"path","assets/pixel.png"}}}};
    plan(J::array({resource,skillImage}),J::array());
    assert(posted.dump().contains("Unique automatic rule") && !posted.dump().contains("Unique template"));
    tasks.sync();
    tasks.sync();
    J read={{"action","hierarchy"},{"args",J::object()}};
    J batch=J::array({J{{"task","Research one"},{"reads",J::array({read})}},J{{"task","Research two"}}});
    J research={{"action","investigate"},{"args",{{"assignments",batch}}}};
    plan(J::array({research}),J::array());
    assert(posted.dump().contains("Unique template") && posted.dump().contains("data:image/png"));
    tasks.sync();
    auto& turnWithChildren=live.turns.back();
    assert(turnWithChildren.research.size()==2 && turnWithChildren.research[0].job && turnWithChildren.research[1].job);
    auto firstChild=receive(true);
    assert(!posted.contains("tools") && !posted.dump().contains("Parent private history") && posted.dump().contains("Unique project rule"));
    auto secondChild=receive(true);
    assert(posted.at("messages").front().at("content").get<std::string>().contains(Ember::engineGuide));
    assert(!posted.contains("tools") && posted.dump().contains("Unique manual rule"));
    reply(secondChild,answer);
    reply(firstChild,answer);
    until("child results",{},[&]{tasks.sync(); return bool(live.job);});
    assert(turnWithChildren.requests==6 && turnWithChildren.research[0].tokens==15 && turnWithChildren.research[1].findings=="Hello");
    auto parent=receive(true);
    assert(posted.dump().contains("Research two") && posted.dump().contains("Hello"));
    reply(parent,answer);
    until("parent follow-up",live.job,[&]{tasks.sync();return !live.busy();});
    assert(tasks.saveVault());
    Ember::Chats withChildren(ai);
    withChildren.openVault(projectRoot);
    assert(withChildren.current().turns.back().research.size()==2 && !withChildren.current().busy());
    sendTask("Next parent");
    plan(J::array({research}),J::array());
    tasks.sync();
    auto pendingChild=live.turns.back().research.at(0).job;
    auto one=receive(true);
    auto two=receive(true);
    tasks.stop();
    until("child cancellation",pendingChild,[&]{return pendingChild->done();});
    assert(!live.busy() && pendingChild->result().error==Ember::cancelled);
    closesocket(one);
    closesocket(two);
    research["args"]["assignments"][0]["reads"][0]=remove;
    sendTask("Invalid child");
    plan(J::array({research}),J::array());
    assert(!live.busy() && live.turns.back().error.contains("invalid editor plan"));
    ai.skills.textOnly=true;
    sendTask("@manual Review");
    auto plain=receive(true);
    assert(!posted.contains("tools") && posted.dump().contains("Unique manual rule") && posted.dump().contains("Unique project rule"));
    reply(plain,answer);
    until("plain skills",live.job,[&]{tasks.sync();return !live.busy();});
    puts("Manual and automatic skills, reference loading, parallel subagents, cancellation and text-only requests passed");
    ai.skills.textOnly=false;
    live.mentions["@[Files: Old.cs]"]={"Files","asset-id"};
    live.mentions["@[Scene Objects: Cube]"]={"Scene Objects","object-id"};
    tasks.vault.resolve=[](auto& id){return id=="asset-id"?"Assets/New.cs":"";};
    int reads=0;
    tasks.editor.execute=[&](auto& step) -> J {
        ++reads;
        if (step.action=="hierarchy") return J::array({{{"id","object-id"},{"name","Renamed"}}});
        if (step.action=="inspect") { assert(step.args.at("object")=="object-id"); return "Latest object"; }
        assert(step.action=="read_code" && step.args.at("path")=="Assets/New.cs");
        return "Latest buffer";
    };
    assert(ai.setPermissions(defaults & ~Code).empty());
    sendTask("Explain @[Files: Old.cs] and @[Scene Objects: Cube]");
    assert(!live.job && live.turns.back().plan.blocked==Code && !reads);
    tasks.grant(false);
    auto references=receive(true);
    assert(posted.dump().contains("Latest object") && posted.dump().contains("Latest buffer") && posted.dump().contains("Assets/New.cs"));
    reply(references,answer);
    until("stable references",live.job,[&]{tasks.sync();return !live.busy();});
    assert(reads==3);
    tasks.vault.resolve=[](auto&){return "";};
    sendTask("Explain @[Files: Old.cs]");
    assert(!live.job && live.turns.back().error.contains("Missing reference"));
    GameFiles::write(root/"AGENTS.md","Unreviewed change");
    sendTask("Test trust");
    assert(!live.job && live.turns.back().error.contains("AGENTS.md"));
    puts("Reference permissions, stable IDs, deleted files and project trust passed");
    assert(ai.CleanUp());
    closesocket(server);
    WSACleanup();
}
