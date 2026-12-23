#include "ModuleAI.h"
#include "EmberCredentials.h"
#include "EmberHttp.h"
#include "EmberProtocol.h"
#include "GameConfig.h"
#include "LSUUID.h"
#include <SDL3/SDL.h>
#include <wincred.h>
#include <algorithm>
#include <cmath>

#pragma comment(lib, "advapi32.lib")

using namespace Ember;
using Json = nlohmann::json;

namespace Ember
{
    void to_json(Json& json, const Provider& provider) { json = providerName(provider); }
    void from_json(const Json& json, Provider& provider)
    {
        for (auto item : {Provider::OpenAI, Provider::Anthropic, Provider::DeepSeek, Provider::OpenCode,
                          Provider::Ollama, Provider::LMStudio, Provider::LlamaCpp, Provider::Unsloth}) {
            if (json == providerName(item)) {
                provider = item;
                return;
            }
        }
        throw std::runtime_error("Unknown provider.");
    }
    NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Profile, id, name, provider, endpoint, model, maxTokens,
        temperature, reasoning, stream, timeout, hasKey)
    NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Usage, input, output, cached, reasoning)
    NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(ImageOptions, profile, model, size, quality, count, transparent, comfy)
    NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(ModelInfo, name, revision, contextWindow, maxOutput, efforts, defaultEffort, inputs)
}

namespace
{
    std::string configurationResult(const char* action, std::string error)
    {
        reportFailure(action, error);
        return error;
    }

    // A user can have editors for different projects open at once.
    struct PreferenceLock
    {
        HANDLE handle = CreateMutexW(nullptr, FALSE, L"Local\\LightsteamEmberPreferences");
        PreferenceLock()
        {
            const auto result = WaitForSingleObject(handle, 1000);
            if (result != WAIT_OBJECT_0 && result != WAIT_ABANDONED) {
                if (handle) CloseHandle(handle);
                throw std::runtime_error("Ember preferences are busy.");
            }
        }
        ~PreferenceLock() { ReleaseMutex(handle); CloseHandle(handle); }
    };

    std::wstring target(const Profile& profile)
    {
        // Binding to the destination prevents a modified preferences file from rerouting a key.
        const auto id = "Lightsteam/Ember/" + profile.id + "/" + providerName(profile.provider) + "/" + profile.endpoint;
        return {id.begin(), id.end()};
    }

    bool writeKey(const Profile& profile, const std::string& value)
    {
        auto name = target(profile);
        if (value.empty())
            return CredDeleteW(name.c_str(), CRED_TYPE_GENERIC, 0) || GetLastError() == ERROR_NOT_FOUND;
        CREDENTIALW item{};
        item.Type = CRED_TYPE_GENERIC;
        item.TargetName = name.data();
        item.Persist = CRED_PERSIST_LOCAL_MACHINE;
        item.CredentialBlob = reinterpret_cast<LPBYTE>(const_cast<char*>(value.data()));
        item.CredentialBlobSize = static_cast<DWORD>(value.size());
        return CredWriteW(&item, 0) != FALSE;
    }

    bool readKey(const Profile& profile, Secret& secret)
    {
        PCREDENTIALW item = nullptr;
        if (!CredReadW(target(profile).c_str(), CRED_TYPE_GENERIC, 0, &item)) {
            if (GetLastError() == ERROR_NOT_FOUND) return false;
            throw std::runtime_error("Cannot access Windows Credential Manager.");
        }
        secret.value.assign(reinterpret_cast<const char*>(item->CredentialBlob), item->CredentialBlobSize);
        SecureZeroMemory(item->CredentialBlob, item->CredentialBlobSize);
        CredFree(item);
        return true;
    }

    std::string validate(const Profile& p)
    {
        if (p.name.find_first_not_of(" \t") == std::string::npos || p.name.size() > 128 ||
            p.name.find_first_of("\r\n\0", 0, 3) != p.name.npos || p.name.contains("##"))
            return "Enter a profile name of up to 128 bytes without ##.";
        if (p.model.find_first_of("\r\n\0", 0, 3) != p.model.npos)
            return "Enter a valid model ID.";
        if (p.timeout < 1 || p.timeout > 3600) return "Enter a timeout from 1 to 3600 seconds.";
        if (p.maxTokens < 0 || p.maxTokens > 10000000) return "Enter 0 to 10000000 output tokens.";
        if (!std::isfinite(p.temperature) || (p.temperature < 0 && p.temperature != -1) ||
            p.temperature > (p.provider == Provider::Anthropic ? 1.f : 2.f)) return "Invalid temperature.";
        if (!p.reasoning.empty() && !std::ranges::contains(reasoningOptions(p), p.reasoning))
            return "Choose an available reasoning effort.";
        return validateEndpoint(p);
    }
}

namespace Ember
{
    void saveSkillSettings(const fs::path& path,const std::string& data,std::string& revision)
    {
        PreferenceLock lock;
        if (fs::exists(path) ? GameFiles::read(path)!=revision : !revision.empty())
            throw std::runtime_error("Skill settings changed in another editor. Refresh and try again.");
        GameFiles::replace(path,data);
        revision=data;
    }
}

Secret::~Secret()
{
    SecureZeroMemory(value.data(), value.size());
}

void Secret::read(const Profile& profile)
{
    if (!readKey(profile, *this)) throw std::runtime_error("Saved API key not found. Enter it again.");
}

bool ModuleAI::Init()
{
    try {
        if (directory.empty()) {
            std::unique_ptr<char, decltype(&SDL_free)> path(SDL_GetPrefPath("Lightsteam", "Engine"), SDL_free);
            if (!path) throw std::runtime_error("No preference directory.");
            directory = std::filesystem::path(reinterpret_cast<const char8_t*>(path.get()));
        }
        skills.open(directory, GameFiles::binaries() / "Resources/Defaults/skills");
        const auto file = directory / "ember.json";
        if (std::filesystem::exists(file)) {
            const auto data = GameFiles::read(file);
            const auto json = Json::parse(data);
            Settings loaded{json.at("enabled"), json.at("active"), json.at("profiles")};
            // Pre-existing profiles retain per-action prompts until explicitly switched.
            const int mode = json.value("approvalMode", 0);
            loaded.approvals.mode = mode >= 0 && mode <= 2 ? ApprovalMode(mode) : ApprovalMode::Ask;
            loaded.verbosity = Verbosity(std::clamp(json.value("verbosity",1),0,2));
            if (json.contains("actionPolicies")) {
                auto& policies = json.at("actionPolicies");
                for (auto& rule : approvalRules) {
                    const int value = policies.value(rule.key,int(rule.minimum));
                    loaded.approvals.custom[rule.key] = value >= int(rule.minimum) && value <= int(Policy::Deny)
                        ? Policy(value) : Policy::Ask;
                }
            }
            loaded.images = json.value("images", ImageOptions{});
            loaded.automaticCompilation = json.value("automaticCompilation", false);
            loaded.correctionLimit = std::clamp(json.value("correctionLimit",3),0,10);
            loaded.requestLimit = std::max(0, json.value("requestLimit", 100));
            if (json.contains("permissions")) {
                const auto& grants = json.at("permissions");
                loaded.permissions = 0;
                for (auto panel : panels)
                    if (grants.value(panel.title, false)) loaded.permissions |= panel.bit;
            }
            for (size_t i = 0; i < loaded.profiles.size(); ++i) {
                auto& profile = loaded.profiles[i];
                const auto& entry = json.at("profiles")[i];
                if (entry.contains("inputOverrides")) entry.at("inputOverrides").get_to(profile.inputOverrides);
                if (entry.contains("modelInfo")) {
                    auto models = std::make_shared<Models>();
                    (*models)[profile.model] = entry.at("modelInfo").get<ModelInfo>();
                    profile.models = std::move(models);
                }
                if (profile.id.size() != 36 || profile.id.find_first_not_of("0123456789abcdef-") != std::string::npos ||
                    std::ranges::count(loaded.profiles, profile.id, &Profile::id) != 1 || !validate(profile).empty())
                    throw std::runtime_error("Invalid profile.");
            }
            if (!loaded.active.empty() && !std::ranges::contains(loaded.profiles, loaded.active, &Profile::id))
                throw std::runtime_error("Unknown profile.");
            revision = data;
            settings = std::move(loaded);
        }
    } catch (...) {
        status = "Ember preferences could not be loaded. Check ember.json in Lightsteam user preferences.";
        reportFailure("Loading preferences", status);
    }
    try {
        const auto file = directory / "ember-usage.json";
        if (!directory.empty() && std::filesystem::exists(file)) totals = Json::parse(GameFiles::read(file)).get<Totals>();
    } catch (...) {
        status = "Cannot load Ember token totals. Check ember-usage.json in Lightsteam user preferences.";
        reportFailure("Loading token totals", status);
    }
    return true; // Optional editor services must not prevent the project from opening.
}

const Profile* ModuleAI::find(const std::string& id) const
{
    const auto it = std::ranges::find(profiles(), id, &Profile::id);
    return it == profiles().end() ? nullptr : &*it;
}

const Profile* ModuleAI::active() const { return find(settings.active); }

std::string ModuleAI::commit(Settings next, const Profile* changed, const std::string& newKey, bool clearKey)
try
{
    if (directory.empty()) return "The Lightsteam user preferences directory is unavailable.";
    PreferenceLock lock;
    const auto file = directory / "ember.json";
    if (std::filesystem::exists(file) ? revision.empty() || GameFiles::read(file) != revision : !revision.empty())
        return "Ember preferences changed on disk. Reopen the editor before editing them.";
    Json profiles = next.profiles;
    // Keep only the selected model's last known details between sessions.
    for (size_t i = 0; i < next.profiles.size(); ++i) {
        const auto& p = next.profiles[i];
        if (!p.inputOverrides.empty()) profiles[i]["inputOverrides"] = p.inputOverrides;
        if (!p.models || !p.models->contains(p.model)) continue;
        // A refresh can change supported effort levels before the user applies
        // a new choice. An unrelated settings save must still be loadable.
        if (!p.reasoning.empty() && !std::ranges::contains(reasoningOptions(p), p.reasoning)) continue;
        profiles[i]["modelInfo"] = p.modelInfo();
    }
    Json grants;
    for (auto panel : panels) grants[panel.title] = (next.permissions & panel.bit) != 0;
    auto data = Json{{"enabled", next.enabled}, {"active", next.active}, {"profiles", std::move(profiles)},
                     {"approvalMode",int(next.approvals.mode)},{"actionPolicies",next.approvals.custom},
                     {"verbosity",int(next.verbosity)},{"automaticCompilation",next.automaticCompilation},{"requestLimit",next.requestLimit},
                     {"correctionLimit",next.correctionLimit},{"images",next.images},{"permissions", std::move(grants)}}.dump(2);
    const auto* old = changed ? find(changed->id) : nullptr;
    const bool replacing = !newKey.empty();
    const bool removing = old && old->hasKey && (clearKey || !changed->hasKey ||
        _wcsicmp(target(*old).c_str(), target(*changed).c_str()) != 0);
    Secret previous;
    if (old && old->hasKey && (replacing || removing)) readKey(*old, previous);
    if (replacing && !writeKey(*changed, newKey)) return "Cannot save the key in Windows Credential Manager.";
    if (removing && !writeKey(*old, {})) {
        if (replacing) writeKey(*changed, {});
        return "Cannot remove the key from Windows Credential Manager.";
    }
    try {
        GameFiles::replace(file, data);
    } catch (...) {
        if (replacing) writeKey(*changed, {});
        if (!previous.value.empty() && !writeKey(*old, previous.value))
            return "Could not restore the previous API key. Re-enter it before using this profile.";
        throw;
    }
    revision = std::move(data);
    settings = std::move(next);
    return {};
}
catch (const std::exception&)
{
    return "Could not save Ember preferences. Check file access and Windows Credential Manager.";
}

std::string ModuleAI::setImages(ImageOptions options)
{
    auto next = settings;
    next.images = std::move(options);
    return configurationResult("Saving image settings",commit(std::move(next)));
}

std::string ModuleAI::setApprovals(Approvals value)
{
    auto next = settings;
    next.approvals = std::move(value);
    return configurationResult("Saving action approvals", commit(std::move(next)));
}

std::string ModuleAI::setVerbosity(Verbosity value)
{
    auto next = settings;
    next.verbosity = value;
    return configurationResult("Saving chat view", commit(std::move(next)));
}

std::string ModuleAI::setAutomaticCompilation(bool value)
{
    auto next = settings;
    next.automaticCompilation = value;
    return configurationResult("Saving automatic compilation", commit(std::move(next)));
}

std::string ModuleAI::setCorrectionLimit(int value)
{
    auto next = settings;
    next.correctionLimit = std::clamp(value,0,10);
    return configurationResult("Saving correction limit", commit(std::move(next)));
}

std::string ModuleAI::setRequestLimit(int value)
{
    auto next = settings;
    next.requestLimit = std::max(0, value);
    return configurationResult("Saving task request limit", commit(std::move(next)));
}

std::string ModuleAI::setPermissions(Permissions value)
{
    auto next = settings;
    next.permissions = value;
    auto error = commit(std::move(next));
    if (!error.empty()) settings.permissions &= value; // Revocations still apply to this session.
    return configurationResult("Saving permissions", std::move(error));
}

std::string ModuleAI::enable(bool value)
{
    auto next = settings;
    next.enabled = value;
    auto error = commit(std::move(next));
    if (!value) {
        // A stale or read-only preferences file must never keep requests running.
        settings.enabled = false;
        for (auto& worker : workers) worker.job->cancel();
        if (!error.empty()) error = "Disabled for this session only. " + error;
    }
    return configurationResult(value ? "Enabling Ember" : "Disabling Ember", std::move(error));
}

std::string ModuleAI::select(const std::string& id)
{
    if (!find(id)) return configurationResult("Profile selection", "Choose a saved profile.");
    auto next = settings;
    next.active = id;
    return configurationResult("Profile selection", commit(std::move(next)));
}

void ModuleAI::rememberModels(const Profile& source, std::shared_ptr<const Models> models)
{
    auto it = std::ranges::find(settings.profiles, source.id, &Profile::id);
    if (it == settings.profiles.end() || it->provider != source.provider || it->endpoint != source.endpoint) return;
    it->models = std::move(models);
    // A cached model can be selected before its updated effort levels arrive.
    if (!it->reasoning.empty() && !it->modelInfo().efforts.empty() &&
        !std::ranges::contains(reasoningOptions(*it), it->reasoning)) {
        it->reasoning.clear();
        if (!supportsTemperature(*it)) it->temperature = -1;
    }
}

std::string ModuleAI::save(Profile& draft, const std::string& newKey, bool clearKey, bool activate)
{
    if (auto error = validate(draft); !error.empty()) return configurationResult("Profile save", std::move(error));
    if (newKey.size() > CRED_MAX_CREDENTIAL_BLOB_SIZE ||
        std::ranges::any_of(newKey, [](unsigned char ch) { return ch < 33 || ch > 126; }))
        return configurationResult("Profile save", "Check the API key for spaces, length or invalid characters.");
    for (const auto& p : profiles())
        if (p.name == draft.name && p.id != draft.id) return configurationResult("Profile save", "Choose a unique profile name.");
    auto next = settings;
    auto updated = draft;
    const auto* old = find(draft.id);
    clearKey = clearKey && newKey.empty();
    updated.hasKey = !newKey.empty() || (old && !clearKey && old->hasKey &&
        old->provider == draft.provider && old->endpoint == draft.endpoint);
    if (draft.id.empty()) {
        updated.id = LS_UUID::Generate();
        if (next.profiles.empty()) next.active = updated.id;
        next.profiles.push_back(updated);
    } else {
        if (!old) return configurationResult("Profile save", "This profile no longer exists.");
        *std::ranges::find(next.profiles, updated.id, &Profile::id) = updated;
    }
    if (activate) next.active = updated.id;
    auto error = commit(std::move(next), &updated, newKey, clearKey);
    if (error.empty()) draft = std::move(updated);
    return configurationResult("Profile save", std::move(error));
}

std::string ModuleAI::remove(const std::string& id)
{
    const auto* old = find(id);
    if (!old) return configurationResult("Profile removal", "This profile no longer exists.");
    auto next = settings;
    std::erase_if(next.profiles, [&](const Profile& p) { return p.id == id; });
    if (next.active == id) next.active.clear(); // Never fall back to another provider.
    return configurationResult("Profile removal", commit(std::move(next), old, {}, true));
}

Usage ModuleAI::usage(Provider provider, const std::string& model) const
{
    auto group = totals.find(providerName(provider));
    if (group == totals.end()) return {};
    auto entry = group->second.find(model);
    return entry == group->second.end() ? Usage{} : entry->second;
}

void ModuleAI::recordUsage(const Worker& worker)
{
    const auto& u = worker.job->result().usage;
    if (!(u.input || u.output || u.cached || u.reasoning)) return;
    try {
        PreferenceLock lock;
        const auto file = directory / "ember-usage.json";
        if (std::filesystem::exists(file)) totals = Json::parse(GameFiles::read(file)).get<Totals>();
        auto& sum = totals[providerName(worker.provider)][worker.model];
        sum.input += u.input.value_or(0);
        sum.output += u.output.value_or(0);
        sum.cached += u.cached.value_or(0);
        sum.reasoning += u.reasoning.value_or(0);
        GameFiles::replace(file, Json(totals).dump(2));
    } catch (...) {
        status = "Could not update Ember token totals. Check ember-usage.json in Lightsteam user preferences.";
        reportFailure("Saving token totals", status);
    }
}
