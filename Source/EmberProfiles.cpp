#include "ModuleAI.h"
#include "Tools/NlohmannUtilities.h"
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
		for (Ember::Provider item : {Provider::OpenAI, Provider::ChatGPT, Provider::Anthropic, Provider::ClaudeCode, Provider::DeepSeek,
				 Provider::OpenCode, Provider::Ollama, Provider::LMStudio, Provider::LlamaCpp, Provider::Unsloth})
		{
			if (json == ProviderName(item))
			{
				provider = item;
				return;
			}
		}
		throw std::runtime_error("Unknown provider.");
	}
	NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Profile, id, name, provider, endpoint, model, maxTokens, temperature, reasoning, stream, timeout, hasKey)
	NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(ImageOptions, profile, model, size, quality, count, transparent, comfy)
	NLOHMANN_JSON_SERIALIZE_ENUM(ImageRoute,
		{{ImageRoute::Unknown, "unknown"}, {ImageRoute::Unsupported, "unsupported"}, {ImageRoute::Responses, "responses"},
			{ImageRoute::Images, "images"}, {ImageRoute::Chat, "chat"}, {ImageRoute::Messages, "messages"}})
	NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(ModelInfo, name, revision, contextWindow, maxOutput, efforts, defaultEffort, inputs,
		effortUnsupported, thinkingToggle, imageRoute, webSearch)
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
			const unsigned long result = WaitForSingleObject(handle, 1000);
			if (result != WAIT_OBJECT_0 && result != WAIT_ABANDONED)
			{
				if (handle)
					CloseHandle(handle);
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
		Ember::Provider provider = KeyProvider(profile.provider);
		const std::string id = "Lightsteam/Ember/" + profile.id + "/" + ProviderName(provider) + "/" + profile.endpoint;
		return {id.begin(), id.end()};
	}

	bool WriteKey(const Profile& profile, const std::string& value)
	{
		std::wstring name = Target(profile);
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
			if (GetLastError() == ERROR_NOT_FOUND)
				return false;
			throw std::runtime_error("Cannot access Windows Credential Manager.");
		}
		secret.value.assign(reinterpret_cast<const char*>(item->CredentialBlob), item->CredentialBlobSize);
		SecureZeroMemory(item->CredentialBlob, item->CredentialBlobSize);
		CredFree(item);
		return true;
	}

	constexpr const char* harnessFile = "ember-harness.json";

	std::string HarnessKey(const Profile& profile)
	{
		return std::string(ProviderName(profile.provider)) + "/" + profile.model;
	}

	std::map<std::string, Harness> ReadHarnesses(const std::filesystem::path& file)
	{
		std::map<std::string, Harness> result;
		if (!std::filesystem::exists(file))
			return result;
		const nlohmann::json data = Json::parse(GameFiles::Read(file));
		if (data.at("format") != 1)
			throw std::runtime_error("Unknown tuning format.");
		for (const NlohmannUtilities::Item<const nlohmann::json>& modelEntry : data.at("models").items())
		{
			const std::string& model = modelEntry.key();
			const nlohmann::json& harness = modelEntry.value();
			result[model] = ReadHarness(harness);
		}
		return result;
	}

	std::string Validate(const Profile& p)
	{
		if (p.provider == Provider::ChatGPT && p.chatGPTAccount.empty())
			return "Select a ChatGPT account first.";
		if (p.name.find_first_not_of(" \t") == std::string::npos || p.name.size() > 128 ||
			p.name.find_first_of("\r\n\0", 0, 3) != p.name.npos || p.name.contains("##"))
		{
			return "Enter a profile name of up to 128 bytes without ##.";
		}
		if (p.model.find_first_of("\r\n\0", 0, 3) != p.model.npos)
		{
			return "Enter a valid model ID.";
		}
		if (p.timeout < 0 || p.timeout > 3600)
			return "Enter 0 for no timeout or 1 to 3600 seconds.";
		if (p.maxTokens < 0 || p.maxTokens > 10000000)
			return "Enter 0 to 10000000 output tokens.";
		const auto validSize = [](const std::pair<const std::string, uint64_t>& entry)
		{
			return entry.second >= 1024 && entry.second <= 100000000;
		};
		if (!std::ranges::all_of(p.windowOverrides, validSize))
			return "Enter 0 or 1024 to 100000000 context tokens.";
		if (!std::ranges::all_of(p.compactAt, validSize))
			return "Invalid auto-compact threshold.";
		if (!std::isfinite(p.temperature) || (p.temperature < 0 && p.temperature != -1) ||
			p.temperature > (p.provider == Provider::Anthropic ? 1.f : 2.f))
			return "Invalid temperature.";
		if (!p.reasoning.empty() && p.reasoning != "default" && !std::ranges::contains(ReasoningOptions(p), p.reasoning))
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
	if (!ReadKey(profile, *this))
		throw std::runtime_error("Saved API key not found. Enter it again.");
}

bool ModuleAI::Init()
{
	try
	{
		if (directory.empty())
		{
			std::unique_ptr<char, decltype(&SDL_free)> path(SDL_GetPrefPath("Lightsteam", "Engine"), SDL_free);
			if (!path)
				throw std::runtime_error("No preference directory.");
			directory = std::filesystem::path(reinterpret_cast<const char8_t*>(path.get()));
		}
		skills.Open(directory, GameFiles::Binaries() / "Resources/Defaults/skills");
		catalog.Open(directory / "ember-prices.json");
		LoadHarnesses();
		const std::filesystem::path file = directory / "ember.json";
		if (std::filesystem::exists(file))
		{
			const std::string data = GameFiles::Read(file);
			const nlohmann::json json = Json::parse(data);
			Settings loaded{json.at("enabled"), json.at("active"), json.at("profiles")};
			loaded.verbosity = Verbosity(std::clamp(json.value("verbosity", 1), 0, 2));
			const nlohmann::json approvals = json.value("approvals", Json::object());
			auto readPolicy = [](int value)
			{
				if (value < 0 || value > int(Policy::Deny))
				{
					return Policy::Ask;
				}
				return Policy(value);
			};
			loaded.approvals.global = readPolicy(approvals.value("global", int(Policy::Automatic)));
			const nlohmann::json overrides = approvals.value("overrides", Json::object());
			for (const Ember::ApprovalRule& rule : approvalRules)
			{
				if (overrides.contains(rule.key))
				{
					const nlohmann::json& entry = overrides.at(rule.key);
					loaded.approvals.overrides[rule.key] = {readPolicy(entry.at("policy").get<int>()), entry.at("enabled").get<bool>()};
				}
			}
			loaded.images = json.value("images", ImageOptions{});
			loaded.automaticCompilation = json.value("automaticCompilation", false);
			loaded.autoTesting = json.value("autoTesting", false);
			loaded.correctionLimit = std::clamp(json.value("correctionLimit", 3), 0, 10);
			loaded.webLimit = std::max(0, json.value("webLimit", 10));
			loaded.requestLimit = std::max(0, json.value("requestLimit", 100));
			if (json.contains("permissions"))
			{
				const nlohmann::json& grants = json.at("permissions");
				loaded.permissions = 0;
				for (Ember::Panel panel : panels)
				{
					const char* previousTitle = panel.bit == Access::Chat ? previousChatTitle
						: panel.bit == Access::Scene ? previousSceneTitle : nullptr;
					const bool previous = previousTitle && grants.value(previousTitle, false);
					if (grants.value(panel.title, previous))
						loaded.permissions |= panel.bit;
				}
			}
			for (size_t i = 0; i < loaded.profiles.size(); ++i)
			{
				Ember::Profile& profile = loaded.profiles[i];
				const nlohmann::json& entry = json.at("profiles")[i];
				if (profile.provider == Provider::ChatGPT)
				{
					profile.chatGPTAccount = entry.at("chatGPTAccount").get<std::string>();
					profile.stream = true;
				}
				if (entry.contains("inputOverrides"))
					entry.at("inputOverrides").get_to(profile.inputOverrides);
				if (entry.contains("windowOverrides"))
					entry.at("windowOverrides").get_to(profile.windowOverrides);
				if (entry.contains("compactAt"))
					entry.at("compactAt").get_to(profile.compactAt);
				if (entry.contains("modelInfo"))
				{
					std::shared_ptr<std::map<std::string, Ember::ModelInfo>> models = std::make_shared<Models>();
					(*models)[profile.model] = entry.at("modelInfo").get<ModelInfo>();
					profile.models = std::move(models);
				}
				if (entry.contains("modelEfforts"))
					entry.at("modelEfforts").get_to(profile.modelEfforts);
				else if (!profile.reasoning.empty())
					profile.modelEfforts[profile.model] = profile.reasoning;
				if (entry.contains("rejectedEfforts"))
					entry.at("rejectedEfforts").get_to(profile.rejectedEfforts);
				profile.RestoreEffort();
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
	return true; // Optional editor services must not prevent the project from opening.
}

void ModuleAI::LoadHarnesses()
try
{
	harnesses = ReadHarnesses(directory / harnessFile);
}
catch (const std::exception&)
{
	harnesses.clear();
	ReportFailure("Loading Ember tuning", "Ember runs without tuning. Check ember-harness.json in Lightsteam user preferences.");
}

const Harness& ModuleAI::GetHarness() const
{
	static const Harness normal;
	const Ember::Profile* profile = Active();
	const Ember::Harness* tuned = profile ? FindHarness(*profile) : nullptr;
	return tuned ? *tuned : normal;
}

const Harness* ModuleAI::FindHarness(const Profile& profile) const
{
	const std::map<std::string, Ember::Harness>::const_iterator it = harnesses.find(HarnessKey(profile));
	return it == harnesses.end() ? nullptr : &it->second;
}

std::string ModuleAI::SetHarness(const Profile& profile, const Harness* harness)
try
{
	PreferenceLock lock;
	const std::filesystem::path file = directory / harnessFile;
	// Another editor may have tuned a different model since this one started.
	std::map<std::string, Ember::Harness> next = ReadHarnesses(file);
	if (harness)
		next[HarnessKey(profile)] = *harness;
	else
		next.erase(HarnessKey(profile));
	Json models = Json::object();
	for (const std::pair<const std::string, Ember::Harness>& modelEntry : next)
	{
		const std::string& model = modelEntry.first;
		const Ember::Harness& tuned = modelEntry.second;
		models[model] = SaveHarness(tuned);
	}
	GameFiles::Replace(file, Json{{"format", 1}, {"models", std::move(models)}}.dump(2));
	harnesses = std::move(next);
	return {};
}
catch (const std::exception&)
{
	return ConfigurationResult("Saving Ember tuning", "Could not save Ember tuning. Check ember-harness.json and file access.");
}

const Profile* ModuleAI::Find(const std::string& id) const
{
	const std::vector<Ember::Profile>::const_iterator it = std::ranges::find(Profiles(), id, &Profile::id);
	return it == Profiles().end() ? nullptr : &*it;
}

const Profile* ModuleAI::Active() const
{
	return Find(settings.active);
}

std::string ModuleAI::Commit(Settings next, const Profile* changed, const std::string& newKey, bool clearKey)
try
{
	if (directory.empty())
		return "The Lightsteam user preferences directory is unavailable.";
	PreferenceLock lock;
	const std::filesystem::path file = directory / "ember.json";
	if (std::filesystem::exists(file) ? revision.empty() || GameFiles::Read(file) != revision : !revision.empty())
	{
		return "Ember preferences changed on disk. Reopen the editor before editing them.";
	}
	Json profiles = next.profiles;
	// Keep only the selected model's last known details between sessions.
	for (size_t i = 0; i < next.profiles.size(); ++i)
	{
		const Ember::Profile& p = next.profiles[i];
		if (p.provider == Provider::ChatGPT)
			profiles[i]["chatGPTAccount"] = p.chatGPTAccount;
		if (!p.inputOverrides.empty())
			profiles[i]["inputOverrides"] = p.inputOverrides;
		if (!p.windowOverrides.empty())
			profiles[i]["windowOverrides"] = p.windowOverrides;
		if (!p.compactAt.empty())
			profiles[i]["compactAt"] = p.compactAt;
		profiles[i]["modelEfforts"] = p.modelEfforts;
		if (!p.rejectedEfforts.empty())
			profiles[i]["rejectedEfforts"] = p.rejectedEfforts;
		if (!p.models || !p.models->contains(p.model))
			continue;
		profiles[i]["modelInfo"] = p.GetModelInfo();
	}
	Json grants;
	for (Ember::Panel panel : panels)
	{
		grants[panel.title] = (next.permissions & panel.bit) != 0;
	}
	Json overrides = Json::object();
	for (const std::pair<const std::string, Ember::ApprovalOverride>& keyEntry : next.approvals.overrides)
	{
		const std::string& key = keyEntry.first;
		const Ember::ApprovalOverride& entry = keyEntry.second;
		overrides[key] = {{"policy", int(entry.policy)}, {"enabled", entry.enabled}};
	}
	std::string data = Json{{"enabled", next.enabled}, {"active", next.active}, {"profiles", std::move(profiles)},
		{"approvals", {{"global", int(next.approvals.global)}, {"overrides", std::move(overrides)}}}, {"verbosity", int(next.verbosity)},
		{"automaticCompilation", next.automaticCompilation}, {"autoTesting", next.autoTesting}, {"requestLimit", next.requestLimit},
		{"webLimit", next.webLimit}, {"correctionLimit", next.correctionLimit}, {"images", next.images}, {"permissions", std::move(grants)}}
						   .dump(2);
	const Ember::Profile* old = changed ? Find(changed->id) : nullptr;
	const bool replacing = !newKey.empty();
	const bool removing = old && old->hasKey && (clearKey || !changed->hasKey || _wcsicmp(Target(*old).c_str(), Target(*changed).c_str()) != 0);
	Secret previous;
	if (old && old->hasKey && (replacing || removing))
		ReadKey(*old, previous);
	if (replacing && !WriteKey(*changed, newKey))
		return "Cannot save the key in Windows Credential Manager.";
	if (removing && !WriteKey(*old, {}))
	{
		if (replacing)
			WriteKey(*changed, {});
		return "Cannot remove the key from Windows Credential Manager.";
	}
	try
	{
		GameFiles::Replace(file, data);
	}
	catch (...)
	{
		if (replacing)
			WriteKey(*changed, {});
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
	ModuleAI::Settings next = settings;
	next.images = std::move(options);
	return ConfigurationResult("Saving image settings", Commit(std::move(next)));
}

std::string ModuleAI::SetApprovals(Approvals value)
{
	ModuleAI::Settings next = settings;
	next.approvals = std::move(value);
	return ConfigurationResult("Saving action approvals", Commit(std::move(next)));
}

std::string ModuleAI::SetVerbosity(Verbosity value)
{
	ModuleAI::Settings next = settings;
	next.verbosity = value;
	return ConfigurationResult("Saving chat view", Commit(std::move(next)));
}

std::string ModuleAI::SetAutomaticCompilation(bool value)
{
	ModuleAI::Settings next = settings;
	next.automaticCompilation = value;
	return ConfigurationResult("Saving automatic compilation", Commit(std::move(next)));
}

std::string ModuleAI::SetAutoTesting(bool value)
{
	ModuleAI::Settings next = settings;
	next.autoTesting = value;
	return ConfigurationResult("Saving Auto-testing", Commit(std::move(next)));
}

std::string ModuleAI::SetCorrectionLimit(int value)
{
	ModuleAI::Settings next = settings;
	next.correctionLimit = std::clamp(value, 0, 10);
	return ConfigurationResult("Saving correction limit", Commit(std::move(next)));
}

std::string ModuleAI::SetWebLimit(int value)
{
	ModuleAI::Settings next = settings;
	next.webLimit = std::max(0, value);
	return ConfigurationResult("Saving web research limit", Commit(std::move(next)));
}

std::string ModuleAI::SetRequestLimit(int value)
{
	ModuleAI::Settings next = settings;
	next.requestLimit = std::max(0, value);
	return ConfigurationResult("Saving task request limit", Commit(std::move(next)));
}

std::string ModuleAI::SetPermissions(Permissions value)
{
	ModuleAI::Settings next = settings;
	next.permissions = value;
	std::string error = Commit(std::move(next));
	if (!error.empty())
		settings.permissions &= value; // Revocations still apply to this session.
	return ConfigurationResult("Saving permissions", std::move(error));
}

std::string ModuleAI::Enable(bool value)
{
	ModuleAI::Settings next = settings;
	next.enabled = value;
	std::string error = Commit(std::move(next));
	if (!value)
	{
		// A stale or read-only preferences file must never keep requests running.
		settings.enabled = false;
		for (ModuleAI::Worker& worker : workers)
		{
			worker.job->Cancel();
		}
		catalog.Stop();
		if (!error.empty())
			error = "Disabled for this session only. " + error;
	}
	return ConfigurationResult(value ? "Enabling Ember" : "Disabling Ember", std::move(error));
}

std::string ModuleAI::Select(const std::string& id)
{
	if (!Find(id))
		return ConfigurationResult("Profile selection", "Choose a saved profile.");
	ModuleAI::Settings next = settings;
	next.active = id;
	return ConfigurationResult("Profile selection", Commit(std::move(next)));
}

void ModuleAI::RememberModels(const Profile& source, std::shared_ptr<const Models> models)
{
	std::vector<Ember::Profile>::iterator it = std::ranges::find(settings.profiles, source.id, &Profile::id);
	if (it == settings.profiles.end() || !SameConnection(*it, source))
		return;
	const std::map<std::string, std::vector<std::string>> blocked = it->rejectedEfforts;
	const Ember::WebSupport web = it->GetModelInfo().webSearch;
	const Ember::ImageRoute images = it->GetModelInfo().imageRoute;
	it->RefreshEfforts(std::move(models));
	if (it->rejectedEfforts != blocked || images != it->GetModelInfo().imageRoute || web != it->GetModelInfo().webSearch)
	{
		ConfigurationResult("Save model capabilities", Commit(settings));
	}
}

void Profile::SetEffort(const std::string& value)
{
	reasoning = value;
	if (value.empty())
		modelEfforts.erase(model);
	else
		modelEfforts[model] = value;
	if (!SupportsTemperature(*this))
		temperature = -1;
}

void Profile::RefreshEfforts(std::shared_ptr<const Models> catalog)
{
	discoveryFailed = !catalog;
	if (catalog)
	{
		models = std::move(catalog);
		for (const std::pair<const std::string, Ember::ModelInfo>& idEntry : *models)
		{
			const std::string& id = idEntry.first;
			const Ember::ModelInfo& info = idEntry.second;
			std::map<std::string, std::vector<std::string>>::iterator blocked = rejectedEfforts.find(id);
			if (blocked == rejectedEfforts.end() || info.effortUnsupported)
				continue;
			std::erase_if(blocked->second, [&](const std::string& level)
			{
				return std::ranges::contains(info.efforts, level) || (level == "none" && info.thinkingToggle);
			});
			if (blocked->second.empty())
				rejectedEfforts.erase(blocked);
		}
	}
	RestoreEffort();
}

void ModuleAI::RejectEffort(const Request& request)
{
	std::vector<Ember::Profile>::iterator it = std::ranges::find(settings.profiles, request.effortProfile, &Profile::id);
	if (it == settings.profiles.end() || it->endpoint != request.effortEndpoint || request.sentEffort.empty())
		return;
	std::vector<std::string>& blocked = it->rejectedEfforts[request.effortModel];
	if (std::ranges::contains(blocked, request.sentEffort))
		return;
	blocked.push_back(request.sentEffort);
	if (it->model == request.effortModel)
		it->RestoreEffort();
	ConfigurationResult("Remember rejected effort", Commit(settings));
}

std::string ModuleAI::Save(Profile& draft, const std::string& newKey, bool clearKey, bool activate)
{
	if (std::string error = Validate(draft); !error.empty())
		return ConfigurationResult("Profile save", std::move(error));
	if (UsesPlan(draft.provider) && !newKey.empty())
		return "Select API key authentication to save a key.";
	if (newKey.size() > CRED_MAX_CREDENTIAL_BLOB_SIZE ||
		std::ranges::any_of(newKey, [](unsigned char ch)
	{
		return ch < 33 || ch > 126;
	}))
	{
		return ConfigurationResult("Profile save", "Check the API key for spaces, length or invalid characters.");
	}
	for (const Ember::Profile& p : Profiles())
	{
		if (p.name == draft.name && p.id != draft.id)
			return ConfigurationResult("Profile save", "Choose a unique profile name.");
	}
	ModuleAI::Settings next = settings;
	Ember::Profile updated = draft;
	const Ember::Profile* old = Find(draft.id);
	if (!updated.model.empty() && (!old || old->model != updated.model || old->reasoning != updated.reasoning))
	{
		if (!updated.reasoning.empty() || !updated.modelEfforts.contains(updated.model))
			updated.SetEffort(updated.reasoning);
	}
	clearKey = clearKey && newKey.empty();
	if (updated.provider != Provider::ChatGPT)
		updated.chatGPTAccount.clear();
	else
		updated.stream = true;
	updated.hasKey = !newKey.empty() || (old && !clearKey && old->hasKey && Target(*old) == Target(updated));
	if (draft.id.empty())
	{
		updated.id = LS_UUID::Generate();
		if (next.profiles.empty())
			next.active = updated.id;
		next.profiles.push_back(updated);
	}
	else
	{
		if (!old)
			return ConfigurationResult("Profile save", "This profile no longer exists.");
		*std::ranges::find(next.profiles, updated.id, &Profile::id) = updated;
	}
	if (activate)
		next.active = updated.id;
	std::string error = Commit(std::move(next), &updated, newKey, clearKey);
	if (error.empty())
		draft = std::move(updated);
	return ConfigurationResult("Profile save", std::move(error));
}

std::string ModuleAI::Remove(const std::string& id)
{
	const Ember::Profile* old = Find(id);
	if (!old)
		return ConfigurationResult("Profile removal", "This profile no longer exists.");
	ModuleAI::Settings next = settings;
	std::erase_if(next.profiles, [&](const Profile& p)
	{
		return p.id == id;
	});
	if (next.active == id)
		next.active.clear(); // Never fall back to another provider.
	return ConfigurationResult("Profile removal", Commit(std::move(next), old, {}, true));
}

void ModuleAI::OpenUsage(const std::filesystem::path& file)
{
	try
	{
		usageError.clear();
		usage.Open(file);
	}
	catch (...)
	{
		usageError = "Cannot load this project's token usage. Check usage.json in Ember's Vault.";
		ReportFailure("Loading token usage", usageError);
	}
}

void ModuleAI::AddUsage(const ModelUsage& amounts)
{
	if (!usage.IsOpen() || amounts.empty())
		return;
	try
	{
		PreferenceLock lock;
		for (const std::pair<const Ember::UsageKey, Ember::Usage>& modelEntry : amounts)
		{
			const Ember::UsageKey& model = modelEntry.first;
			const Ember::Usage& amount = modelEntry.second;
			usage.Record(Today(), model, amount);
		}
	}
	catch (...)
	{
		usageError = "Could not update this project's token usage. Check usage.json in Ember's Vault.";
		ReportFailure("Saving token usage", usageError);
	}
}

void ModuleAI::RecordUsage(const Worker& worker)
{
	const Result& result = worker.job->GetResult();
	const bool rejected = result.httpStatus >= 400; // The provider did no work.
	if (!usage.IsOpen() || worker.model.empty() || rejected)
	{
		return;
	}
	try
	{
		PreferenceLock lock;
		usage.Record(Today(), {ProviderName(worker.provider), worker.model}, MeasureRequest(result, worker.job->Charged()));
		usageError.clear();
	}
	catch (...)
	{
		usageError = "Could not update this project's token usage. Check usage.json in Ember's Vault.";
		ReportFailure("Saving token usage", usageError);
	}
}
