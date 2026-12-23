#include "ModuleAI.h"
#include "EmberVault.h"
#include "EmberHttp.h"
#include "EmberProtocol.h"
#include "EmberCredentials.h"
#include <algorithm>
#include <chrono>
#include <stdexcept>

using namespace Ember;

namespace Ember
{
    void reportFailure(const char* action, const std::string& reason, const char* provider, std::string_view model, LOG_TYPE level)
    {
        if (reason.empty() || reason == cancelled) return;
        std::string message = level==LOG_TYPE::ATTENTION ? "[WARNING] [Ember] " :
            level==LOG_TYPE::SUCCESS ? "[SUCCESS] [Ember] " : "[ERROR] [Ember] ";
        message += action;
        if (level==LOG_TYPE::ERRO) message+=" failed";
        if (provider) message.append("\nProvider: ").append(provider);
        if (!model.empty() && model.size() <= 160 && !sensitiveText(model) &&
            model.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_.:/@+") == model.npos)
            message.append("\nModel: ").append(model);
        message.append(level==LOG_TYPE::SUCCESS ? "\n" : "\nReason: ").append(reason);
        LOG(level, "%s", message.c_str());
    }

    const char* providerName(Provider provider)
    {
        switch (provider) {
        case Provider::OpenAI: return "OpenAI";
        case Provider::Anthropic: return "Anthropic";
        case Provider::DeepSeek: return "DeepSeek";
        case Provider::OpenCode: return "OpenCode";
        case Provider::Ollama: return "Ollama";
        case Provider::LMStudio: return "LM Studio";
        case Provider::LlamaCpp: return "llama.cpp";
        case Provider::Unsloth: return "Unsloth Studio";
        }
        throw std::runtime_error("Unknown AI provider.");
    }

    bool local(Provider provider)
    {
        return provider == Provider::Ollama || provider == Provider::LMStudio ||
               provider == Provider::LlamaCpp || provider == Provider::Unsloth;
    }

    std::string defaultEndpoint(Provider provider)
    {
        switch (provider) {
        case Provider::OpenAI: return "https://api.openai.com";
        case Provider::Anthropic: return "https://api.anthropic.com";
        case Provider::DeepSeek: return "https://api.deepseek.com";
        case Provider::OpenCode: return "https://opencode.ai";
        case Provider::Ollama: return "http://localhost:11434";
        case Provider::LMStudio: return "http://localhost:1234";
        case Provider::LlamaCpp: return "http://localhost:8080";
        case Provider::Unsloth: return "http://127.0.0.1:8888";
        }
        throw std::runtime_error("Unknown AI provider.");
    }

    std::string requestCount(int used, int limit)
    {
        auto count = std::to_string(used);
        if (limit) count += "/" + std::to_string(limit);
        return count;
    }

    std::string Operation::takeText()
    {
        std::lock_guard lock(mutex);
        return std::exchange(pending, {});
    }

    const Result& Operation::result() const
    {
        if (!done()) throw std::logic_error("The request is still in progress.");
        return response;
    }
}

ModuleAI::ModuleAI(Application* app, std::filesystem::path preferences)
    : Module(app), directory(std::move(preferences))
{
    name = "Ember";
}

ModuleAI::~ModuleAI()
{
    CleanUp();
}

Job ModuleAI::test(const Profile& draft, const std::string& newKey, bool clearKey)
{
    return start(Task::ConnectionTest, &draft, newKey, clearKey, std::nullopt);
}

Job ModuleAI::discover(const Profile& profile)
{
    return start(Task::Discovery, &profile, {}, false, std::nullopt);
}

Job ModuleAI::generate(Request request)
{
    if (request.image) {
        auto* source=find(request.image->profile);
        if (source) {
            auto profile=*source;
            profile.model=request.image->model;
            return start(Task::Generation,&profile,{},false,std::move(request));
        }
        return start(Task::Generation,nullptr,{},false,std::move(request));
    }
    return start(Task::Generation, active(), {}, false, std::move(request));
}

Job ModuleAI::start(Task task, const Profile* profile, const std::string& newKey, bool clearKey,
                    std::optional<Request> request)
{
    const char* action = task == Task::Generation ? "Generation" :
                         task == Task::Discovery ? "Model discovery" : "Connection test";
    auto job = std::make_shared<Operation>();
    auto fail = [&](const char* reason) {
        job->response.error = reason;
        reportFailure(action, reason, profile ? providerName(profile->provider) : nullptr,
                      profile && request ? std::string_view(profile->model) : std::string_view{});
        job->complete = true;
        return job;
    };
    if (!enabled()) return fail("Enable Ember in Configuration first.");
    if (!profile) return fail("Choose an active Ember profile.");
    if (request && profile->model.empty()) return fail("Choose a model for this profile.");
    if (request && request->input.empty()) return fail("Enter a request.");
    if (profile->timeout < 1 || profile->timeout > 3600) return fail("Enter a timeout from 1 to 3600 seconds.");
    if (auto error = validateEndpoint(*profile); !error.empty()) return fail(error.c_str());
    if (workers.size() >= 16) return fail("Too many active requests. Wait for one to finish.");
    const auto* saved = find(profile->id);
    const bool reuse = newKey.empty() && !clearKey && saved && saved->hasKey &&
        saved->provider == profile->provider && saved->endpoint == profile->endpoint;
    if (!reuse && newKey.empty() && !local(profile->provider)) return fail("Enter an API key.");

    try {
        auto key = std::make_shared<Secret>();
        if (reuse) key->read(*saved);
        else key->value = newKey;
        workers.push_back({action, profile->provider, request ? profile->model : std::string{}, job, {}});
        workers.back().thread = std::jthread([job, task, p = *profile, request = std::move(request), key]() mutable {
            auto start = std::chrono::steady_clock::now();
            auto elapsed = [start] {
                return int(std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now() - start).count());
            };
            auto& out = job->response;
            auto stop = job->stop.get_token();
            unsigned status = 0;
            try {
                if (!request) {
                    std::string cursor;
                    int pages = 0;
                    do {
                        if (++pages > 100) throw std::runtime_error("Too many model list pages.");
                        std::string body;
                        http(p, key->value, modelsPath(p.provider, cursor), {}, stop, status,
                            [&](std::string_view bytes) { body.append(bytes); });
                        cursor = readModels(p.provider, body, out.models);
                    } while (!cursor.empty());
                    if (task == Task::Discovery && out.models.empty()) out.error = "No models returned.";
                } else if (request->image) {
                    generateImages(p,key->value,*request,stop,status,out);
                } else {
                    Decoder decoder(p, out, [&](const std::string& text) {
                        if (p.stream && !out.firstTextMs) out.firstTextMs = elapsed();
                        std::lock_guard lock(job->mutex);
                        job->pending += text;
                    });
                    http(p, key->value, generationPath(p.provider), encode(p, *request), stop, status,
                        [&](std::string_view bytes) { decoder.feed(bytes); });
                    decoder.finish();
                    if (!request->schema.is_null() && out.calls.empty()) {
                        out.structured = nlohmann::json::parse(out.text, nullptr, false);
                        if (out.structured.is_discarded()) throw std::runtime_error("The model returned invalid JSON.");
                    }
                }
            } catch (const InvalidReply& error) {
                out.correctable = request && request->number>0 && !request->image;
                if (out.correctable && error.expectsTool && !request->tools.empty()) request->expectsTool=true;
                out.error = error.what();
            } catch (const std::runtime_error& error) {
                out.error = error.what();
            } catch (...) {
                out.error = "Unable to process the provider response.";
            }
            out.httpStatus=status;
            if (request && request->number>0) job->original=std::move(*request);
            if (stop.stop_requested()) { out.error = cancelled; out.correctable=false; }
            else if (!out.correctable && !out.error.empty() && status) out.error += "\nHTTP status: " + std::to_string(status);
            if (!out.error.empty()) {
                out.models.clear();
                out.calls.clear();
                out.structured = nullptr;
            }
            out.elapsedMs = elapsed();
            job->complete = true;
        });
    } catch (const std::system_error&) {
        if (!workers.empty() && workers.back().job == job) workers.pop_back();
        return fail("Unable to start an AI request worker.");
    } catch (const std::runtime_error& error) {
        return fail(error.what());
    }
    return job;
}

void ModuleAI::finish(const Worker& worker)
{
    const auto& result=worker.job->result();
    if (!result.correctable && !result.error.empty() && result.error!=cancelled) {
        const auto& request=worker.job->original;
        auto detail=result.error;
        if (request.number) detail+="\nRequest: "+Ember::requestCount(request.number,request.limit);
        reportFailure(request.subagent?"Subagent generation":worker.action,detail,providerName(worker.provider),worker.model);
    }
    recordUsage(worker);
}

UpdateStatus ModuleAI::Update()
{
    std::erase_if(workers, [this](const Worker& worker) {
        if (!worker.job->done()) return false;
        finish(worker);
        return true;
    });
    return UPDATE_CONTINUE;
}

bool ModuleAI::CleanUp()
{
    for (auto& worker : workers) worker.job->cancel();
    for (auto& worker : workers) {
        worker.thread.join();
        finish(worker);
    }
    workers.clear();
    return true;
}
