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
	void to_json(Json& json, const Provider& provider)
	{
		json = ProviderName(provider);
	}
	void from_json(const Json& json, Provider& provider)
	{
		for (auto item : {Provider::OpenAI, Provider::Anthropic, Provider::DeepSeek, Provider::OpenCode,
				 Provider::Ollama, Provider::LMStudio, Provider::LlamaCpp, Provider::Unsloth})
		{
			if (json == ProviderName(item))
			{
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
	std::string ConfigurationResult(const char* action, std::string error)
	{
		ReportFailure(action, error);
		return error;
	}

	// A user can have editors for different projects open at once.
	struct PreferenceLock
	{
		HANDLE handle = CreateMutexW(nullptr, FALSE, L"Local\\LightsteamEmberPreferences");
		PreferenceLock()
		{
			const auto result = WaitForSingleObject(handle, 1000);
			if (result != WAIT_OBJECT_0 && result != WAIT_ABANDONED)
			{
				if (handle) CloseHandle(handle);
				throw std::runtime_error("Ember preferences are busy.");
			}
		}
		~PreferenceLock()
		{
			ReleaseMutex(handle);
			CloseHandle(handle);
		}
	};

	std::wstring Target(const Profile& profile)
	{
		// Binding to the destination prevents a modified preferences file from rerouting a key.
		const auto id = "Lightsteam/Ember/" + profile.id + "/" + ProviderName(profile.provider) + "/" + profile.endpoint;
		return {id.begin(), id.end()};
	}

	bool WriteKey(const Profile& profile, const std::string& value)
	{
		auto name = Target(profile);
		if (value.empty())
		{
			return CredDeleteW(name.c_str(), CRED_TYPE_GENERIC, 0) || GetLastError() == ERROR_NOT_FOUND;
		}
		CREDENTIALW item{};
		item.Type = CRED_TYPE_GENERIC;
		item.TargetName = name.data();
		item.Persist = CRED_PERSIST_LOCAL_MACHINE;
		item.CredentialBlob = reinterpret_cast<LPBYTE>(const_cast<char*>(value.data()));
		item.CredentialBlobSize = static_cast<DWORD>(value.size());
		return CredWriteW(&item, 0) != FALSE;
	}

	bool ReadKey(const Profile& profile, Secret& secret)
	{
		PCREDENTIALW item = nullptr;
		if (!CredReadW(Target(profile).c_str(), CRED_TYPE_GENERIC, 0, &item))
		{
			if (GetLastError() == ERROR_NOT_FOUND) return false;
			throw std::runtime_error("Cannot access Windows Credential Manager.");
		}
		secret.value.assign(reinterpret_cast<const char*>(item->CredentialBlob), item->CredentialBlobSize);
		SecureZeroMemory(item->CredentialBlob, item->CredentialBlobSize);
		CredFree(item);
		return true;
	}

	std::string Validate(const Profile& p)
	{
		if (p.name.find_first_not_of(" \t") == std::string::npos || p.name.size() > 128 ||
			p.name.find_first_of("\r\n\0", 0, 3) != p.name.npos || p.name.contains("##"))
		{
			return "Enter a profile name of up to 128 bytes without ##.";
		}
		if (p.model.find_first_of("\r\n\0", 0, 3) != p.model.npos)
		{
			return "Enter a valid model ID.";
		}
		if (p.timeout < 1 || p.timeout > 3600) return "Enter a timeout from 1 to 3600 seconds.";
		if (p.maxTokens < 0 || p.maxTokens > 10000000) return "Enter 0 to 10000000 output tokens.";
		const auto validSize = [](const auto& entry) { return entry.second >= 1024 && entry.second <= 100000000; };
		if (!std::ranges::all_of(p.windowOverrides, validSize)) return "Enter 0 or 1024 to 100000000 context tokens.";
		if (!std::ranges::all_of(p.compactAt, validSize)) return "Invalid auto-compact threshold.";
		if (!std::isfinite(p.temperature) || (p.temperature < 0 && p.temperature != -1) ||
			p.temperature > (p.provider == Provider::Anthropic ? 1.f : 2.f)) return "Invalid temperature.";
		if (!p.reasoning.empty() && !std::ranges::contains(ReasoningOptions(p), p.reasoning))
		{
			return "Choose an available reasoning effort.";
		}
		return ValidateEndpoint(p);
	}
}

namespace Ember
{
	void SaveSkillSettings(const fs::path& path, const std::string& data, std::string& revision)
	{
		PreferenceLock lock;
		if (fs::exists(path) ? GameFiles::Read(path) != revision : !revision.empty())
		{
			throw std::runtime_error("Skill settings changed in another editor. Refresh and try again.");
		}
		GameFiles::Replace(path, data);
		revision = data;
	}
}

Secret::~Secret()
{
	SecureZeroMemory(value.data(), value.size());
}

void Secret::Read(const Profile& profile)
{
	if (!ReadKey(profile, *this)) throw std::runtime_error("Saved API key not found. Enter it again.");
}

bool ModuleAI::Init()
{
	try
	{
		if (directory.empty())
		{
			std::unique_ptr<char, decltype(&SDL_free)> path(SDL_GetPrefPath("Lightsteam", "Engine"), SDL_free);
			if (!path) throw std::runtime_error("No preference directory.");
			directory = std::filesystem::path(reinterpret_cast<const char8_t*>(path.get()));
		}
		skills.Open(directory, GameFiles::Binaries() / "Resources/Defaults/skills");
		catalog.Open(directory / "ember-prices.json");
		const auto file = directory / "ember.json";
		if (std::filesystem::exists(file))
		{
			const auto data = GameFiles::Read(file);
			const auto json = Json::parse(data);
			Settings loaded{json.at("enabled"), json.at("active"), json.at("profiles")};
			// Pre-existing profiles retain per-action prompts until explicitly switched.
			const int mode = json.value("approvalMode", 0);
			loaded.approvals.mode = mode >= 0 && mode <= 2 ? ApprovalMode(mode) : ApprovalMode::Ask;
			loaded.verbosity = Verbosity(std::clamp(json.value("verbosity", 1), 0, 2));
			if (json.contains("actionPolicies"))
			{
				auto& policies = json.at("actionPolicies");
				for (auto& rule : approvalRules)
				{
					const int value = policies.value(rule.key, int(rule.minimum));
					loaded.approvals.custom[rule.key] = value >= int(rule.minimum) && value <= int(Policy::Deny)
						? Policy(value)
						: Policy::Ask;
				}
			}
			loaded.images = json.value("images", ImageOptions{});
			loaded.automaticCompilation = json.value("automaticCompilation", false);
			loaded.correctionLimit = std::clamp(json.value("correctionLimit", 3), 0, 10);
			loaded.requestLimit = std::max(0, json.value("requestLimit", 100));
			if (json.contains("permissions"))
			{
				const auto& grants = json.at("permissions");
				loaded.permissions = 0;
				for (auto panel : panels)
				{
					if (grants.value(panel.title, false)) loaded.permissions |= panel.bit;
				}
			}
			for (size_t i = 0; i < loaded.profiles.size(); ++i)
			{
				auto& profile = loaded.profiles[i];
				const auto& entry = json.at("profiles")[i];
				if (entry.contains("inputOverrides")) entry.at("inputOverrides").get_to(profile.inputOverrides);
				if (entry.contains("windowOverrides")) entry.at("windowOverrides").get_to(profile.windowOverrides);
				if (entry.contains("compactAt")) entry.at("compactAt").get_to(profile.compactAt);
				if (entry.contains("modelInfo"))
				{
					auto models = std::make_shared<Models>();
					(*models)[profile.model] = entry.at("modelInfo").get<ModelInfo>();
					profile.models = std::move(models);
				}
				if (profile.id.size() != 36 || profile.id.find_first_not_of("0123456789abcdef-") != std::string::npos ||
					std::ranges::count(loaded.profiles, profile.id, &Profile::id) != 1 || !Validate(profile).empty())
				{
					throw std::runtime_error("Invalid profile.");
				}
			}
			if (!loaded.active.empty() && !std::ranges::contains(loaded.profiles, loaded.active, &Profile::id))
			{
				throw std::runtime_error("Unknown profile.");
			}
			revision = data;
			settings = std::move(loaded);
		}
	}
	catch (...)
	{
		status = "Ember preferences could not be loaded. Check ember.json in Lightsteam user preferences.";
		ReportFailure("Loading preferences", status);
	}
	try
	{
		const auto file = directory / "ember-usage.json";
		if (!directory.empty() && std::filesystem::exists(file)) totals = Json::parse(GameFiles::Read(file)).get<Totals>();
	}
	catch (...)
	{
		status = "Cannot load Ember token totals. Check ember-usage.json in Lightsteam user preferences.";
		ReportFailure("Loading token totals", status);
	}
	return true; // Optional editor services must not prevent the project from opening.
}

const Profile* ModuleAI::Find(const std::string& id) const
{
	const auto it = std::ranges::find(Profiles(), id, &Profile::id);
	return it == Profiles().end() ? nullptr : &*it;
}

const Profile* ModuleAI::Active() const
{
	return Find(settings.active);
}

std::string ModuleAI::Commit(Settings next, const Profile* changed, const std::string& newKey, bool clearKey)
try
{
	if (directory.empty()) return "The Lightsteam user preferences directory is unavailable.";
	PreferenceLock lock;
	const auto file = directory / "ember.json";
	if (std::filesystem::exists(file) ? revision.empty() || GameFiles::Read(file) != revision : !revision.empty())
	{
		return "Ember preferences changed on disk. Reopen the editor before editing them.";
	}
	Json profiles = next.profiles;
	// Keep only the selected model's last known details between sessions.
	for (size_t i = 0; i < next.profiles.size(); ++i)
	{
		const auto& p = next.profiles[i];
		if (!p.inputOverrides.empty()) profiles[i]["inputOverrides"] = p.inputOverrides;
		if (!p.windowOverrides.empty()) profiles[i]["windowOverrides"] = p.windowOverrides;
		if (!p.compactAt.empty()) profiles[i]["compactAt"] = p.compactAt;
		if (!p.models || !p.models->contains(p.model)) continue;
		// A refresh can change supported effort levels before the user applies
		// a new choice. An unrelated settings save must still be loadable.
		if (!p.reasoning.empty() && !std::ranges::contains(ReasoningOptions(p), p.reasoning)) continue;
		profiles[i]["modelInfo"] = p.GetModelInfo();
	}
	Json grants;
	for (auto panel : panels)
	{
		grants[panel.title] = (next.permissions & panel.bit) != 0;
	}
	auto data = Json{{"enabled", next.enabled}, {"active", next.active}, {"profiles", std::move(profiles)},
		{"approvalMode", int(next.approvals.mode)}, {"actionPolicies", next.approvals.custom},
		{"verbosity", int(next.verbosity)}, {"automaticCompilation", next.automaticCompilation}, {"requestLimit", next.requestLimit},
		{"correctionLimit", next.correctionLimit}, {"images", next.images}, {"permissions", std::move(grants)}}
					.dump(2);
	const auto* old = changed ? Find(changed->id) : nullptr;
	const bool replacing = !newKey.empty();
	const bool removing = old && old->hasKey && (clearKey || !changed->hasKey || _wcsicmp(Target(*old).c_str(), Target(*changed).c_str()) != 0);
	Secret previous;
	if (old && old->hasKey && (replacing || removing)) ReadKey(*old, previous);
	if (replacing && !WriteKey(*changed, newKey)) return "Cannot save the key in Windows Credential Manager.";
	if (removing && !WriteKey(*old, {}))
	{
		if (replacing) WriteKey(*changed, {});
		return "Cannot remove the key from Windows Credential Manager.";
	}
	try
	{
		GameFiles::Replace(file, data);
	}
	catch (...)
	{
		if (replacing) WriteKey(*changed, {});
		if (!previous.value.empty() && !WriteKey(*old, previous.value))
		{
			return "Could not restore the previous API key. Re-enter it before using this profile.";
		}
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

std::string ModuleAI::SetImages(ImageOptions options)
{
	auto next = settings;
	next.images = std::move(options);
	return ConfigurationResult("Saving image settings", Commit(std::move(next)));
}

std::string ModuleAI::SetApprovals(Approvals value)
{
	auto next = settings;
	next.approvals = std::move(value);
	return ConfigurationResult("Saving action approvals", Commit(std::move(next)));
}

std::string ModuleAI::SetVerbosity(Verbosity value)
{
	auto next = settings;
	next.verbosity = value;
	return ConfigurationResult("Saving chat view", Commit(std::move(next)));
}

std::string ModuleAI::SetAutomaticCompilation(bool value)
{
	auto next = settings;
	next.automaticCompilation = value;
	return ConfigurationResult("Saving automatic compilation", Commit(std::move(next)));
}

std::string ModuleAI::SetCorrectionLimit(int value)
{
	auto next = settings;
	next.correctionLimit = std::clamp(value, 0, 10);
	return ConfigurationResult("Saving correction limit", Commit(std::move(next)));
}

std::string ModuleAI::SetRequestLimit(int value)
{
	auto next = settings;
	next.requestLimit = std::max(0, value);
	return ConfigurationResult("Saving task request limit", Commit(std::move(next)));
}

std::string ModuleAI::SetPermissions(Permissions value)
{
	auto next = settings;
	next.permissions = value;
	auto error = Commit(std::move(next));
	if (!error.empty()) settings.permissions &= value; // Revocations still apply to this session.
	return ConfigurationResult("Saving permissions", std::move(error));
}

std::string ModuleAI::Enable(bool value)
{
	auto next = settings;
	next.enabled = value;
	auto error = Commit(std::move(next));
	if (!value)
	{
		// A stale or read-only preferences file must never keep requests running.
		settings.enabled = false;
		for (auto& worker : workers)
		{
			worker.job->Cancel();
		}
		catalog.Stop();
		if (!error.empty()) error = "Disabled for this session only. " + error;
	}
	return ConfigurationResult(value ? "Enabling Ember" : "Disabling Ember", std::move(error));
}

std::string ModuleAI::Select(const std::string& id)
{
	if (!Find(id)) return ConfigurationResult("Profile selection", "Choose a saved profile.");
	auto next = settings;
	next.active = id;
	return ConfigurationResult("Profile selection", Commit(std::move(next)));
}

void ModuleAI::RememberModels(const Profile& source, std::shared_ptr<const Models> models)
{
	auto it = std::ranges::find(settings.profiles, source.id, &Profile::id);
	if (it == settings.profiles.end() || it->provider != source.provider || it->endpoint != source.endpoint) return;
	it->models = std::move(models);
	// A cached model can be selected before its updated effort levels arrive.
	if (!it->reasoning.empty() && !it->GetModelInfo().efforts.empty() &&
		!std::ranges::contains(ReasoningOptions(*it), it->reasoning))
	{
		it->reasoning.clear();
		if (!SupportsTemperature(*it)) it->temperature = -1;
	}
}

std::string ModuleAI::Save(Profile& draft, const std::string& newKey, bool clearKey, bool activate)
{
	if (auto error = Validate(draft); !error.empty()) return ConfigurationResult("Profile save", std::move(error));
	if (newKey.size() > CRED_MAX_CREDENTIAL_BLOB_SIZE ||
		std::ranges::any_of(newKey, [](unsigned char ch) { return ch < 33 || ch > 126; }))
	{
		return ConfigurationResult("Profile save", "Check the API key for spaces, length or invalid characters.");
	}
	for (const auto& p : Profiles())
	{
		if (p.name == draft.name && p.id != draft.id) return ConfigurationResult("Profile save", "Choose a unique profile name.");
	}
	auto next = settings;
	auto updated = draft;
	const auto* old = Find(draft.id);
	clearKey = clearKey && newKey.empty();
	updated.hasKey = !newKey.empty() || (old && !clearKey && old->hasKey && old->provider == draft.provider && old->endpoint == draft.endpoint);
	if (draft.id.empty())
	{
		updated.id = LS_UUID::Generate();
		if (next.profiles.empty()) next.active = updated.id;
		next.profiles.push_back(updated);
	}
	else
	{
		if (!old) return ConfigurationResult("Profile save", "This profile no longer exists.");
		*std::ranges::find(next.profiles, updated.id, &Profile::id) = updated;
	}
	if (activate) next.active = updated.id;
	auto error = Commit(std::move(next), &updated, newKey, clearKey);
	if (error.empty()) draft = std::move(updated);
	return ConfigurationResult("Profile save", std::move(error));
}

std::string ModuleAI::Remove(const std::string& id)
{
	const auto* old = Find(id);
	if (!old) return ConfigurationResult("Profile removal", "This profile no longer exists.");
	auto next = settings;
	std::erase_if(next.profiles, [&](const Profile& p) { return p.id == id; });
	if (next.active == id) next.active.clear(); // Never fall back to another provider.
	return ConfigurationResult("Profile removal", Commit(std::move(next), old, {}, true));
}

Usage ModuleAI::GetUsage(Provider provider, const std::string& model) const
{
	auto group = totals.find(ProviderName(provider));
	if (group == totals.end()) return {};
	auto entry = group->second.find(model);
	return entry == group->second.end() ? Usage{} : entry->second;
}

void ModuleAI::RecordUsage(const Worker& worker)
{
	const auto& u = worker.job->GetResult().usage;
	if (!(u.input || u.output || u.cached || u.reasoning)) return;
	try
	{
		PreferenceLock lock;
		const auto file = directory / "ember-usage.json";
		if (std::filesystem::exists(file)) totals = Json::parse(GameFiles::Read(file)).get<Totals>();
		auto& sum = totals[ProviderName(worker.provider)][worker.model];
		sum.input += u.input.value_or(0);
		sum.output += u.output.value_or(0);
		sum.cached += u.cached.value_or(0);
		sum.reasoning += u.reasoning.value_or(0);
		GameFiles::Replace(file, Json(totals).dump(2));
	}
	catch (...)
	{
		status = "Could not update Ember token totals. Check ember-usage.json in Lightsteam user preferences.";
		ReportFailure("Saving token totals", status);
	}
}
