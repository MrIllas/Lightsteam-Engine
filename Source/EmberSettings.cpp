#include "EmberSettings.h"
#include "NumberField.h"
#include <SDL3/SDL.h>
#include "ModuleAI.h"
#include "EmberProtocol.h"
#include "EmberVault.h"
#include "EmberUsagePanel.h"
#include "EditorTheme.h"
#include <ImGui/imgui_internal.h>
#include <misc/cpp/imgui_stdlib.h>
#include <algorithm>

using namespace Ember;

namespace
{
	void Label(const char* label)
	{
		const float width = ImGui::GetContentRegionAvail().x;
		const float font = ImGui::GetFontSize();
		const float offset = ImMin(12 * font, width * 0.44f);
		if (width > 23 * font && ImGui::CalcTextSize(label).x < offset)
		{
			const float start = ImGui::GetCursorPosX();
			ImGui::AlignTextToFramePadding();
			ImGui::TextUnformatted(label);
			ImGui::SameLine(start + offset);
		}
		else
			ImGui::TextWrapped("%s", label);
	}

	void Status(const std::string& message, ImVec4 color)
	{
		if (message.empty())
			return;
		ImGui::PushStyleColor(ImGuiCol_Text, color);
		ImGui::TextWrapped("%s", message.c_str());
		ImGui::PopStyleColor();
	}

	void Beside(const char* button)
	{
		const ImGuiStyle& style = ImGui::GetStyle();
		const float end = ImGui::GetItemRectMax().x + style.ItemSpacing.x + ImGui::CalcTextSize(button).x + style.FramePadding.x * 2;
		if (end <= ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x)
		{
			ImGui::SameLine();
		}
	}
}

EmberSettings::~EmberSettings()
{
	ClearInput();
	if (test)
		test->Cancel();
}

void EmberSettings::ClearInput()
{
	SecureZeroMemory(key, sizeof(key));
	// ImGui can reapply its last edit when the old field loses focus.
	++keyRevision;
}

void EmberSettings::ResetConnection()
{
	if (test)
		test->Cancel();
	if (login && !login->worker.Ready() && !signingOut)
		login->worker.Cancel();
	test.reset();
	claudeLogin = false;
	planUsage.reset();
	draft.models.reset();
	connection.clear();
	filter.clear();
}

void EmberSettings::ResetModelSelection()
{
	draft.model.clear();
	draft.reasoning.clear();
	draft.modelEfforts.clear();
	draft.rejectedEfforts.clear();
	draft.discoveryFailed = false;
}

void EmberSettings::Load(const Profile* profile)
{
	ResetConnection();
	ClearInput();
	draft = profile ? *profile : Profile{};
	accountsLoaded = false;
	accountMessage.clear();
	savedProfile = draft;
	dirty = clearKey = false;
	loaded = true;
	error.clear();
}

void EmberSettings::DrawProfiles(ModuleAI& ai)
{
	ImGui::SeparatorText("General");
	bool enabled = ai.IsEnabled();
	if (ImGui::Checkbox("Enable Ember", &enabled))
	{
		error = ai.Enable(enabled);
		if (!ai.IsEnabled())
			ResetConnection();
	}
	bool automatic = ai.AutomaticCompilation();
	if (ImGui::Checkbox("Automatically compile Ember script changes", &automatic))
	{
		error = ai.SetAutomaticCompilation(automatic);
	}
	ImGui::SetItemTooltip(
		"Check saved C# changes in an isolated process. A Custom policy that restricts C# checks disables automatic checks on save.");
	bool autoTesting = ai.AutoTesting();
	if (ImGui::Checkbox("Auto-testing", &autoTesting))
	{
		error = ai.SetAutoTesting(autoTesting);
	}
	ImGui::SetItemTooltip(
		"Allow Ember to test gameplay in background Play for new tasks. Turn off to test gameplay yourself. Compilation and visual checks stay available.");
	Label("Conversation view");
	int view = int(ai.GetVerbosity());
	if (ImGui::Combo("##verbosity", &view, "Conversation\0Compact\0Detailed\0"))
	{
		error = ai.SetVerbosity(Verbosity(view));
	}
	int limit = ai.RequestLimit();
	Label("Requests per run");
	if (ImGui::InputInt("##requestLimit", &limit, 1, 5))
	{
		error = ai.SetRequestLimit(limit);
	}
	ImGui::SetItemTooltip("Pause after this many model requests. Resume starts a new allowance. Default 100. Set 0 for unlimited.");
	int webLimit = ai.WebLimit();
	Label("Web requests per task");
	if (ImGui::InputInt("##webLimit", &webLimit, 1, 5))
	{
		error = ai.SetWebLimit(webLimit);
	}
	ImGui::SetItemTooltip("Shared by Ember and workers. A provider can run several searches per request. Default 10. Set 0 for unlimited.");
	int corrections = ai.CorrectionLimit();
	Label("Automatic corrections");
	if (ImGui::SliderInt("##correctionLimit", &corrections, 0, 10, "%d", ImGuiSliderFlags_AlwaysClamp))
	{
		error = ai.SetCorrectionLimit(corrections);
	}
	ImGui::SetItemTooltip(
		"Attempts per invalid reply. After these, Ember can request one fresh editor plan. Each uses one request. Default 3. Set 0 to disable both.");
	const Profile* active = ai.Active();
	Label("Active profile");
	ImGui::BeginDisabled(ai.Profiles().empty());
	if (ImGui::BeginCombo("##active", active ? active->name.c_str() : "Select a saved profile"))
	{
		for (const Ember::Profile& profile : ai.Profiles())
		{
			if (ImGui::Selectable(profile.name.c_str(), active == &profile))
			{
				error = ai.Select(profile.id);
				if (error.empty() && !dirty)
					Load(ai.Active());
				break;
			}
		}
		ImGui::EndCombo();
	}
	ImGui::EndDisabled();

	ImGui::SeparatorText("Providers");
	if (!ai.Profiles().empty())
	{
		ImGui::BeginDisabled(dirty);
		Label("Edit profile");
		if (ImGui::BeginCombo("##edit", draft.id.empty() ? "New profile" : draft.name.c_str()))
		{
			for (const Ember::Profile& profile : ai.Profiles())
			{
				if (ImGui::Selectable(profile.name.c_str(), draft.id == profile.id))
					Load(&profile);
			}
			ImGui::EndCombo();
		}
		if (ImGui::Button("Add profile"))
		{
			Load(nullptr);
			dirty = true;
		}
		Beside("Remove");
		ImGui::BeginDisabled(draft.id.empty());
		if (ImGui::Button("Remove"))
			ImGui::OpenPopup("Remove profile?");
		ImGui::EndDisabled();
		ImGui::EndDisabled();
		if (ImGui::BeginPopupModal("Remove profile?", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
		{
			ImGui::Text("Remove %s and any saved API key?", draft.name.c_str());
			if (draft.provider == Provider::ChatGPT)
				ImGui::TextUnformatted("Shared ChatGPT accounts stay signed in.");
			if (draft.provider == Provider::ClaudeCode)
				ImGui::TextUnformatted("This leaves the Claude Code login unchanged.");
			if (ImGui::Button("Remove"))
			{
				error = ai.Remove(draft.id);
				if (error.empty())
					Load(ai.Active());
				ImGui::CloseCurrentPopup();
			}
			ImGui::SameLine();
			if (ImGui::Button("Cancel"))
				ImGui::CloseCurrentPopup();
			ImGui::EndPopup();
		}
	}
	Label("Profile name");
	dirty |= ImGui::InputTextWithHint("##name", "Name this profile", &draft.name);
	Label("Provider");
	const Ember::Provider current = KeyProvider(draft.provider);
	if (ImGui::BeginCombo("##provider", ProviderName(current)))
	{
		for (Ember::Provider item : {Provider::OpenAI, Provider::Anthropic, Provider::DeepSeek, Provider::OpenCode, Provider::Ollama,
				 Provider::LMStudio, Provider::LlamaCpp, Provider::Unsloth})
		{
			if (ImGui::Selectable(ProviderName(item), item == current) && current != item)
			{
				draft.provider = item;
				draft.chatGPTAccount.clear();
				accountsLoaded = false;
				accountMessage.clear();
				draft.endpoint = DefaultEndpoint(item);
				ResetModelSelection();
				draft.temperature = -1;
				ClearInput();
				clearKey = draft.hasKey;
				ResetConnection();
				dirty = true;
			}
		}
		ImGui::EndCombo();
	}
}

void EmberSettings::DrawKey()
{
	if (Local(draft.provider))
	{
		Label("Server URL");
		if (ImGui::InputTextWithHint("##url", DefaultEndpoint(draft.provider).c_str(), &draft.endpoint))
		{
			// A key entered for the previous server must never follow an address edit.
			ClearInput();
			clearKey = draft.hasKey;
			ResetConnection();
			dirty = true;
		}
		if (draft.endpoint.starts_with("http://"))
		{
			Status("HTTP is unencrypted. Use HTTPS for private data over a network.", EditorTheme::Warning);
		}
	}

	Label("API key");
	const bool saved = draft.hasKey && !clearKey;
	const char* hint = saved				  ? "Saved. Type to replace"
		: draft.provider == Provider::Unsloth ? "Studio key unless keyless access is enabled"
		: Local(draft.provider)				  ? "Optional"
											  : "Enter API key";
	ImGui::PushID(keyRevision);
	if (ImGui::InputTextWithHint(
			"##key", hint, key, sizeof(key), ImGuiInputTextFlags_Password | ImGuiInputTextFlags_NoUndoRedo | ImGuiInputTextFlags_CharsNoBlank))
	{
		ResetConnection();
		dirty = true;
	}
	ImGui::SetItemTooltip("Saved keys are kept in Windows Credential Manager.");
	ImGui::PopID();
	if (saved && ImGui::SmallButton("Clear saved key"))
	{
		ClearInput();
		clearKey = dirty = true;
		ResetConnection();
	}
	if (clearKey && !key[0])
		Status("Saving will remove the previous key.", EditorTheme::Warning);
}

void EmberSettings::RefreshAccounts()
{
	accountsLoaded = true;
	accounts.clear();
	try
	{
		accounts = ChatGPT::Accounts();
	}
	catch (...)
	{
		accountMessage = "Could not read ChatGPT accounts for this Windows user.";
	}
}

bool EmberSettings::DrawChatGPT(ModuleAI& ai)
{
	if (!accountsLoaded)
		RefreshAccounts();
	ImGui::TextWrapped("Eligible requests use your ChatGPT plan or allowed credits. Ember never switches to API billing automatically.");
	if (ImGui::TextLink("Manage usage"))
		SDL_OpenURL(GetProviderDetails(Provider::ChatGPT).manageUrl);

	auto selected = [&]()
	{
		return std::ranges::find(accounts, draft.chatGPTAccount, &ChatGPT::Account::id);
	};
	auto choose = [&](const std::string& id)
	{
		if (id == draft.chatGPTAccount)
			return;
		ResetConnection();
		draft.chatGPTAccount = id;
		ResetModelSelection();
		accountMessage.clear();
		dirty = true;
	};
	constexpr const char* add = "Add a ChatGPT account";
	if (!accounts.empty())
	{
		std::vector<Ember::ChatGPT::Account>::iterator it = selected();
		Label("ChatGPT account");
		ImGui::BeginDisabled(bool(login));
		if (ImGui::BeginCombo("##chatgptAccount", it == accounts.end() ? add : it->label.c_str()))
		{
			for (const Ember::ChatGPT::Account& account : accounts)
			{
				if (ImGui::Selectable(account.label.c_str(), draft.chatGPTAccount == account.id))
				{
					choose(account.id);
					if (account.enabled && ai.IsEnabled() && !test)
						test = ai.Test(draft);
				}
			}
			if (ImGui::Selectable(add, draft.chatGPTAccount.empty()))
				choose({});
			ImGui::EndCombo();
		}
		ImGui::EndDisabled();
	}
	const std::vector<Ember::ChatGPT::Account>::iterator account = selected();
	const bool signedIn = account != accounts.end() && account->signedIn;
	const bool ready = signedIn && account->enabled;
	if (login)
	{
		ImGui::TextDisabled("%s", signingOut ? "Signing out..." : "Finish signing in in your browser.");
		if (!signingOut && ImGui::Button("Cancel sign-in"))
			login->worker.Cancel();
		return false;
	}
	auto start = [&](bool logout)
	{
		ResetConnection();
		signingOut = logout;
		accountMessage.clear();
		if (logout)
			ai.CancelChatGPT(draft.chatGPTAccount);
		try
		{
			login = std::make_unique<ChatGPT::Login>(draft.chatGPTAccount, logout);
		}
		catch (...)
		{
			accountMessage = "Could not start the ChatGPT sign-in worker.";
		}
	};
	if (ready)
		ImGui::TextDisabled("Signed in with ChatGPT");
	else if (signedIn)
		Status("Allow ChatGPT plan usage to continue.", EditorTheme::Warning);
	ImGui::BeginDisabled(!ai.IsEnabled());
	if (ImGui::Button(ready ? "Sign in again" : "Continue with ChatGPT"))
		start(false);
	if (account == accounts.end() && !draft.chatGPTAccount.empty() && !login)
	{
		Status("This account is unavailable on this computer.", EditorTheme::Warning);
		if (ImGui::Button("Use another account"))
			choose({});
	}
	ImGui::EndDisabled();
	if (signedIn)
	{
		Beside("Sign out");
		if (ImGui::Button("Sign out"))
			start(true);
		ImGui::SetItemTooltip("Signs out all Lightsteam profiles using this account on this computer.");
	}
	Status(accountMessage, EditorTheme::Warning);
	if (clearKey)
		Status("Saving will remove the previous key.", EditorTheme::Warning);
	return ready && !login;
}

void EmberSettings::FinishLogin(ModuleAI& ai)
{
	if (login && login->worker.Ready())
	{
		if (draft.provider == Provider::ChatGPT && !login->worker.CancellationRequested())
		{
			if (!login->account.empty())
			{
				ResetConnection();
				if (!signingOut && draft.chatGPTAccount != login->account)
				{
					draft.chatGPTAccount = login->account;
					dirty = true;
				}
				if (login->welcome)
					ImGui::OpenPopup("Using your ChatGPT plan");
				if (!signingOut && login->message.empty() && ai.IsEnabled())
					test = ai.Test(draft);
			}
			accountMessage = login->message;
		}
		login.reset();
		RefreshAccounts();
	}
	if (ImGui::BeginPopupModal("Using your ChatGPT plan", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
	{
		ImGui::TextUnformatted("Eligible requests use your ChatGPT plan or allowed credits.");
		ImGui::TextUnformatted("Manage your usage and app limits in ChatGPT settings.");
		if (ImGui::Button("Got it"))
			ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
	}
}

void EmberSettings::DrawAuthentication()
{
	const Ember::Provider vendor = KeyProvider(draft.provider);
	if (vendor != Provider::OpenAI && vendor != Provider::Anthropic)
		return;

	Label("Authentication");
	int method = UsesPlan(draft.provider) ? 1 : 0;
	const bool anthropic = vendor == Provider::Anthropic;
	ImGui::BeginDisabled(bool(login));
	if (ImGui::Combo("##authentication", &method, anthropic ? "API key\0Claude Code\0" : "API key\0ChatGPT plan\0"))
	{
		ResetConnection();
		ClearInput();
		draft.provider = vendor;
		if (method)
			draft.provider = anthropic ? Provider::ClaudeCode : Provider::ChatGPT;
		draft.chatGPTAccount = draft.provider == Provider::ChatGPT ? savedProfile.chatGPTAccount : "";
		ResetModelSelection();
		accountMessage.clear();
		accountsLoaded = false;
		if (method)
		{
			if (anthropic)
				draft.model = "default";
			draft.stream = true;
			draft.temperature = -1;
			draft.maxTokens = 0;
		}
		if (savedProfile.provider == draft.provider)
		{
			draft.model = savedProfile.model;
			draft.modelEfforts = savedProfile.modelEfforts;
			draft.rejectedEfforts = savedProfile.rejectedEfforts;
			draft.reasoning = savedProfile.reasoning;
			draft.stream = savedProfile.stream;
			draft.maxTokens = savedProfile.maxTokens;
			draft.temperature = savedProfile.temperature;
		}
		dirty = true;
	}
	ImGui::EndDisabled();
}

void EmberSettings::DrawConnection(ModuleAI& ai)
{
	FinishLogin(ai);
	DrawAuthentication();
	if (draft.provider == Provider::ChatGPT)
	{
		if (!DrawChatGPT(ai))
			return;
	}
	else if (draft.provider == Provider::ClaudeCode)
	{
		ImGui::TextWrapped("Uses the account signed in to Claude Code on this PC. Plan limits and any enabled usage credits apply.");
		ImGui::BeginDisabled(!ai.IsEnabled() || bool(test));
		if (ImGui::Button("Sign in with Claude Code"))
		{
			ResetConnection();
			claudeLogin = true;
			test = ai.SignInClaude(draft);
		}
		ImGui::SetItemTooltip("Opens the official Claude Code login. This account is shared with your terminal.");
		ImGui::EndDisabled();
		Beside("Install Claude Code");
		if (ImGui::TextLink("Install Claude Code"))
			SDL_OpenURL("https://code.claude.com/docs/en/setup");
		Beside("Manage usage");
		if (ImGui::TextLink("Manage usage"))
			SDL_OpenURL(GetProviderDetails(draft.provider).manageUrl);
		ImGui::TextWrapped("Already signed in? Test connection to check the login. Model aliases depend on your plan.");
		if (clearKey)
			Status("Saving will remove the previous key.", EditorTheme::Warning);
	}
	else
		DrawKey();

	if (test && test->Done())
	{
		const Ember::Result& result = test->GetResult();
		planUsage = result.planUsage;
		failed = !result.error.empty();
		std::shared_ptr<std::map<std::string, Ember::ModelInfo>> catalog = failed ? nullptr : std::make_shared<Models>(result.models);
		if (draft.provider == Provider::ChatGPT && catalog && !catalog->empty() && draft.model.empty())
		{
			draft.model = std::ranges::min_element(*catalog, {}, [](const std::pair<const std::string, Ember::ModelInfo>& entry)
			{
				return entry.second.listOrder;
			})->first;
			dirty = true;
		}
		draft.RefreshEfforts(catalog);
		if (!key[0] && !clearKey)
			ai.RememberModels(draft, catalog);
		connection = failed ? result.error
							: "Connected in " + std::to_string(result.elapsedMs) + " ms. Found " + std::to_string(result.models.size()) +
				(result.models.size() == 1 ? " model." : " models.");
		if (!failed && draft.provider == Provider::ClaudeCode)
			connection = "Claude Code is signed in. Model access is checked when you send a request.";
		switch (failed ? OpenCodeRoute::Unchecked : result.openCodeRoute)
		{
			case OpenCodeRoute::Unchecked:
				break;
			case OpenCodeRoute::Go:
				connection += " Go allowance available.";
				break;
			case OpenCodeRoute::GoLimited:
				connection += " Go limit reached. OpenCode uses credits only if Use balance is on.";
				break;
			case OpenCodeRoute::NoSubscription:
				connection += " Go does not cover this key. Requests use credits.";
				break;
			case OpenCodeRoute::ModelNotIncluded:
				connection += " Go does not include this model. Requests use credits.";
				break;
		}
		test.reset();
		claudeLogin = false;
	}
	if (test)
	{
		const char* note = claudeLogin ? "Continue in the Claude Code window." : "Checking connection...";
		if (ImGui::Button(claudeLogin ? "Cancel sign-in" : "Cancel test"))
			ResetConnection();
		Beside(note);
		ImGui::TextDisabled("%s", note);
	}
	else
	{
		ImGui::BeginDisabled(!ai.IsEnabled());
		if (ImGui::Button("Test connection"))
		{
			ResetConnection();
			testedModel = draft.model;
			test = ai.Test(draft, key, clearKey && !key[0]);
		}
		ImGui::EndDisabled();
		const char* note = ai.IsEnabled() ? "Refreshes models only" : "Enable Ember to test";
		if (ai.IsEnabled() && draft.provider == Provider::ClaudeCode)
			note = "Checks login without generating text";
		if (ai.IsEnabled() && draft.provider == Provider::OpenCode)
		{
			note = "Checks Go coverage and refreshes models";
		}
		Beside(note);
		ImGui::TextDisabled("%s", note);
	}
	if (draft.provider != Provider::OpenCode || testedModel == draft.model || failed)
	{
		Status(connection, failed ? EditorTheme::Error : EditorTheme::Success);
	}
	if (planUsage && draft.provider == planUsage->provider)
	{
		EmberUsagePanel::DrawPlanCard(*planUsage);
	}
}

void EmberSettings::DrawModel()
{
	Label("Model ID");
	const float width = ImMax(1.f, ImGui::GetContentRegionAvail().x);
	const float gap = ImGui::GetStyle().ItemInnerSpacing.x;
	const bool listed = draft.models && !draft.models->empty();
	if (listed)
		ImGui::SetNextItemWidth(-ImGui::GetFrameHeight() - gap);
	if (ImGui::InputTextWithHint("##model", "Enter a model ID", &draft.model))
	{
		draft.RestoreEffort();
		dirty = true;
	}
	if (!listed)
		return;
	if (!draft.model.empty())
		ImGui::SetItemTooltip("%s", draft.GetModelInfo().Description(draft.model).c_str());

	ImGui::SameLine(0, gap);
	ImGui::SetNextWindowSizeConstraints({width, 0}, {width, ImGui::GetFrameHeightWithSpacing() * 9});
	if (ImGui::BeginCombo("##models", nullptr, ImGuiComboFlags_NoPreview | ImGuiComboFlags_PopupAlignLeft))
	{
		if (ImGui::IsWindowAppearing())
		{
			filter.clear();
			ImGui::SetKeyboardFocusHere();
		}
		ImGui::SetNextItemWidth(-1);
		ImGui::InputTextWithHint("##filter", "Search models", &filter, ImGuiInputTextFlags_EscapeClearsAll);
		bool any = false;
		for (const std::pair<const std::string, Ember::ModelInfo>* entry : draft.ListedModels())
		{
			const std::pair<const std::string, Ember::ModelInfo>& modelPair = *entry;
			const std::string& model = modelPair.first;
			const Ember::ModelInfo& info = modelPair.second;
			const std::string& name = info.name.empty() ? model : info.name;
			if (!filter.empty() && !ImStristr(model.c_str(), nullptr, filter.c_str(), nullptr) &&
				!ImStristr(name.c_str(), nullptr, filter.c_str(), nullptr))
				continue;
			any = true;
			ImGui::PushID(model.c_str());
			if (ImGui::Selectable(name.c_str(), model == draft.model))
			{
				draft.model = model;
				draft.RestoreEffort();
				dirty = true;
			}
			ImGui::SetItemTooltip("%s", info.Description(model).c_str());
			ImGui::PopID();
		}
		if (!any)
			ImGui::TextDisabled("No matching models");
		ImGui::EndCombo();
	}
	if (draft.ModelName() != draft.model)
	{
		ImGui::TextDisabled("%s", draft.ModelName().c_str());
		ImGui::SetItemTooltip("%s", draft.GetModelInfo().Description(draft.model).c_str());
	}
}

void EmberSettings::DrawAdvanced()
{
	const std::vector<std::string> options = ReasoningOptions(draft);
	if (!SupportsTemperature(draft))
		draft.temperature = -1;
	if (!ImGui::CollapsingHeader("Advanced"))
		return;
	if (!draft.model.empty())
	{
		bool manual = draft.inputOverrides.contains(draft.model);
		if (ImGui::Checkbox("Override model input capabilities", &manual))
		{
			if (manual)
				draft.inputOverrides[draft.model] = draft.Inputs();
			else
				draft.inputOverrides.erase(draft.model);
			dirty = true;
		}
		unsigned int inputs = draft.Inputs();
		ImGui::BeginDisabled(!manual);
		bool changed = ImGui::CheckboxFlags("Images", &inputs, unsigned(Vision));
		ImGui::SameLine();
		changed |= ImGui::CheckboxFlags("PDF", &inputs, unsigned(Pdf));
		if (Local(draft.provider))
		{
			changed |= ImGui::CheckboxFlags("Audio", &inputs, unsigned(Audio));
			ImGui::SameLine();
			changed |= ImGui::CheckboxFlags("Video", &inputs, unsigned(Video));
		}
		ImGui::EndDisabled();
		if (changed)
		{
			draft.inputOverrides[draft.model] = inputs;
			dirty = true;
		}

		const std::map<std::string, uint64_t>::iterator custom = draft.windowOverrides.find(draft.model);
		int window = custom == draft.windowOverrides.end() ? 0 : int(custom->second);
		Label("Context window (tokens)");
		if (ImGui::InputInt("##window", &window, 0))
		{
			if (window > 0)
				draft.windowOverrides[draft.model] = window;
			else
				draft.windowOverrides.erase(draft.model);
			dirty = true;
		}
		const uint64_t reported = draft.GetModelInfo().contextWindow;
		ImGui::SetItemTooltip("%s",
			reported ? ("Use 0 for the size reported by the provider (" + std::to_string(reported) + ").").c_str()
					 : "The provider did not report a size. Enter the model's limit to see context percentages.");
	}
	if (!UsesPlan(draft.provider))
	{
		Label("Maximum output tokens");
		dirty |= ImGui::InputInt("##tokens", &draft.maxTokens, 0);
		ImGui::SetItemTooltip("%s",
			draft.provider == Provider::Anthropic ? "Use 0 for 4096 tokens. Anthropic requires an output limit."
												  : "Use 0 for the default output limit.");
	}
	if (!options.empty())
	{
		Label("Reasoning effort");
		if (ImGui::BeginCombo("##reasoning", EffortLabel(draft.reasoning).c_str()))
		{
			auto select = [&](const std::string& value)
			{
				if (ImGui::Selectable(EffortLabel(value).c_str(), draft.reasoning == value))
				{
					draft.SetEffort(value);
					dirty = true;
				}
			};
			select("");
			select("default");
			for (const std::string& option : options)
				select(option);
			ImGui::EndCombo();
		}
	}
	if (SupportsTemperature(draft))
	{
		bool custom = draft.temperature >= 0;
		if (ImGui::Checkbox("Override temperature", &custom))
		{
			draft.temperature = custom ? 1.f : -1.f;
			dirty = true;
		}
		if (custom)
		{
			Label("Temperature");
			const float limit = draft.provider == Provider::Anthropic ? 1.f : 2.f;
			dirty |= ImGui::SliderNumber("##temperature", &draft.temperature, 0.f, limit, "", ImGuiSliderFlags_AlwaysClamp);
		}
	}
	else
		draft.temperature = -1;
	if (draft.provider != Provider::ChatGPT)
		dirty |= ImGui::Checkbox("Stream responses", &draft.stream);
	if (draft.provider == Provider::ClaudeCode)
		ImGui::SetItemTooltip("Plain text can stream. Editor actions are shown after validation.");
	Label("Timeout (seconds)");
	dirty |= ImGui::InputInt("##timeout", &draft.timeout, 0);
	ImGui::SetItemTooltip("0 disables the timeout. Enter 1 to 3600 seconds to limit each request. You can always use Stop.");
}

void EmberSettings::ImageControls(ModuleAI& ai, ImageOptions& opt)
{
	std::vector<Ember::Profile>::const_iterator it = std::ranges::find(ai.Profiles(), opt.profile, &Profile::id);
	ImGui::TextUnformatted("Provider profile");
	ImGui::SetNextItemWidth(-1);
	const char* preview = it == ai.Profiles().end() ? "Select a saved profile" : it->name.c_str();
	if (ImGui::BeginCombo("##imageProvider", opt.Automatic() ? "Automatic (Ember)" : preview))
	{
		if (ImGui::Selectable("Automatic (Ember)", opt.Automatic()))
		{
			opt.profile.clear();
			opt.model.clear();
			opt.comfy = false;
		}
		for (const Ember::Profile& p : ai.Profiles())
		{
			if (UsesPlan(p.provider))
				continue;
			if (ImGui::Selectable(p.name.c_str(), p.id == opt.profile))
			{
				opt.profile = p.id;
				opt.comfy = false;
				opt.model.clear();
				if (p.ImageGeneration() == ImageRoute::Images)
					opt.model = p.model;
			}
		}
		ImGui::EndCombo();
	}
	it = std::ranges::find(ai.Profiles(), opt.profile, &Profile::id);
	if (opt.Automatic())
	{
		ImageOptions resolved = opt;
		std::string issue = ResolveImageOptions(resolved, ai.Active());
		if (!issue.empty())
			ImGui::TextWrapped("%s Choose an image provider above.", issue.c_str());
		else
		{
			const Ember::Profile& active = *ai.Active();
			ImGui::TextWrapped("%s / %s", active.name.c_str(), resolved.model.c_str());
			if (active.GetModelInfo().imageRoute == ImageRoute::Unknown)
			{
				ImGui::TextWrapped("Image support is unconfirmed. Ember will try one request. Charges may apply.");
			}
			else
				ImGui::TextDisabled("%s", ImageWorkflow(resolved));
		}
	}
	else if (it != ai.Profiles().end())
	{
		ImGui::TextDisabled("%s", it->endpoint.c_str());
		if (Local(it->provider) && ImGui::Checkbox("ComfyUI checkpoint workflow", &opt.comfy))
		{
			opt.model.clear();
			opt.transparent = false;
		}
		ImGui::TextUnformatted(opt.comfy ? "Checkpoint filename" : "Image model ID");
		ImGui::SetNextItemWidth(-1);
		ImGui::InputText("##imageModel", &opt.model);
	}
	Label("Size and aspect");
	if (ImGui::BeginCombo("##resolution", opt.size.c_str()))
	{
		for (const char* size : {"1024x1024", "1536x1024", "1024x1536", "512x512", "1280x720", "720x1280"})
		{
			if (ImGui::Selectable(size, opt.size == size))
				opt.size = size;
		}
		ImGui::EndCombo();
	}
	Label("Quality");
	if (ImGui::BeginCombo("##quality", opt.quality.c_str()))
	{
		for (const char* quality : {"auto", "low", "medium", "high"})
		{
			if (ImGui::Selectable(quality, opt.quality == quality))
				opt.quality = quality;
		}
		ImGui::EndCombo();
	}
	Label("Image count");
	ImGui::SliderInt("##count", &opt.count, 1, 4);
	if (!opt.comfy)
		ImGui::Checkbox("Transparent background", &opt.transparent);
	ImGui::TextWrapped("Attach reference images to edit. The chosen provider must support the requested options.");
}

void EmberSettings::DrawImages(ModuleAI& ai)
{
	if (!images)
		images = ai.GetImages();
	ImGui::TextWrapped(
		"Automatic uses Ember's active model when supported. Choose a compatible Images API or ComfyUI profile to override it. Image requests follow your approval settings and may incur charges.");
	ImageControls(ai, *images);
	if (ImGui::Button("Save image settings"))
		imageError = ai.SetImages(*images);
	Status(imageError, EditorTheme::Error);
}

namespace
{
	constexpr const char* policyNames[] = {"Automatic", "Ask once per task", "Always ask", "Never allow"};

	bool PolicyPicker(const char* id, Policy& policy)
	{
		int selected = int(policy);
		if (!ImGui::Combo(id, &selected, policyNames, IM_ARRAYSIZE(policyNames)))
		{
			return false;
		}
		policy = Policy(selected);
		return true;
	}

	void ApprovalFilter(const char* id, const char* all, int& selection, const char* const* names, int count)
	{
		const char* preview = selection == 0 ? all : names[selection - 1];
		if (ImGui::BeginCombo(id, preview))
		{
			if (ImGui::Selectable(all, selection == 0))
			{
				selection = 0;
			}
			for (int i = 0; i < count; ++i)
			{
				if (ImGui::Selectable(names[i], selection == i + 1))
				{
					selection = i + 1;
				}
			}
			ImGui::EndCombo();
		}
	}

	bool DrawApprovalRow(const ApprovalRule& rule, Approvals& settings)
	{
		ImGui::PushID(rule.key);
		ImGui::TableNextRow();
		ImGui::TableNextColumn();
		std::map<std::string, Ember::ApprovalOverride>::iterator entry = settings.overrides.find(rule.key);
		bool enabled = entry != settings.overrides.end() && entry->second.enabled;
		bool changed = ImGui::Checkbox("##override", &enabled);
		ImGui::SetItemTooltip("Override Global for %s", rule.label);
		if (changed)
		{
			std::map<std::string, Ember::ApprovalOverride>::iterator it =
				settings.overrides.try_emplace(rule.key, ApprovalOverride{settings.GetPolicy(rule.key), enabled}).first;
			it->second.enabled = enabled;
		}
		ImGui::TableNextColumn();
		ImGui::AlignTextToFramePadding();
		ImGui::TextWrapped("%s", rule.label);
		const bool vaultDefault = !enabled && settings.global == Policy::Automatic && std::string_view(rule.key) == "vault_inspect";
		if (vaultDefault)
		{
			ImGui::SetItemTooltip(
				"Ember and its workers can inspect game assets when you ask to use the Vault for this task. Other content requires approval.");
		}
		ImGui::TableNextColumn();
		ImGui::BeginDisabled(!enabled);
		ImGui::SetNextItemWidth(-1);
		Policy policy = settings.GetPolicy(rule.key);
		if (vaultDefault)
		{
			if (ImGui::BeginCombo("##policy", "Ask unless requested"))
				ImGui::EndCombo();
		}
		else if (PolicyPicker("##policy", policy))
		{
			settings.overrides.at(rule.key).policy = policy;
			changed = true;
		}
		ImGui::EndDisabled();
		ImGui::PopID();
		return changed;
	}
}

void EmberSettings::DrawApprovals(ModuleAI& ai)
{
	Ember::Approvals settings = ai.GetApprovals();
	const float width = ImGui::GetContentRegionAvail().x;
	const float em = ImGui::GetFontSize();
	const float pickerWidth = ImGui::CalcTextSize("Ask once per task").x + ImGui::GetFrameHeight() * 1.6f;
	ImGui::AlignTextToFramePadding();
	ImGui::TextUnformatted("Global");
	ImGui::SameLine();
	ImGui::SetNextItemWidth(ImMin(pickerWidth, ImGui::GetContentRegionAvail().x));
	bool changed = PolicyPicker("##global", settings.global);
	if (width > pickerWidth + 18 * em)
	{
		ImGui::SameLine();
	}
	ImGui::SetNextItemWidth(-1);
	ImGui::InputTextWithHint("##approvalSearch", "Search approvals...", &approvalSearch, ImGuiInputTextFlags_EscapeClearsAll);

	const float categoryWidth = ImGui::CalcTextSize("Play and Simulation").x + ImGui::GetFrameHeight() * 1.6f;
	ImGui::SetNextItemWidth(ImMin(categoryWidth, width));
	ApprovalFilter("##category", "All categories", approvalCategory, approvalCategories, IM_ARRAYSIZE(approvalCategories));
	if (width > categoryWidth + pickerWidth + em)
	{
		ImGui::SameLine();
	}
	ImGui::SetNextItemWidth(ImMin(pickerWidth, width));
	ApprovalFilter("##policyFilter", "All policies", approvalPolicy, policyNames, IM_ARRAYSIZE(policyNames));
	Beside("    Overridden only");
	ImGui::Checkbox("Overridden only", &overriddenOnly);

	ImGui::Spacing();
	bool found = false;
	ImGui::PushID(approvalSearch.empty() ? "All" : "Filtered");
	for (int i = 0; i < IM_ARRAYSIZE(approvalCategories); ++i)
	{
		if (approvalCategory && approvalCategory != i + 1)
		{
			continue;
		}
		const char* category = approvalCategories[i];
		const ApprovalRule* matches[IM_ARRAYSIZE(approvalRules)];
		int count = 0;
		for (const Ember::ApprovalRule& rule : approvalRules)
		{
			if (std::string_view(rule.category) != category)
			{
				continue;
			}
			std::map<std::string, Ember::ApprovalOverride>::iterator entry = settings.overrides.find(rule.key);
			if (overriddenOnly && (entry == settings.overrides.end() || !entry->second.enabled))
			{
				continue;
			}
			if (approvalPolicy && approvalPolicy != int(settings.GetPolicy(rule.key)) + 1)
			{
				continue;
			}
			if (!approvalSearch.empty() && !ImStristr(rule.label, nullptr, approvalSearch.c_str(), nullptr) &&
				!ImStristr(category, nullptr, approvalSearch.c_str(), nullptr) &&
				!ImStristr(rule.key, nullptr, approvalSearch.c_str(), nullptr))
			{
				continue;
			}
			matches[count++] = &rule;
		}
		if (count == 0)
		{
			continue;
		}
		found = true;
		if (!approvalSearch.empty())
		{
			ImGui::SetNextItemOpen(true);
		}
		if (!ImGui::CollapsingHeader(category, ImGuiTreeNodeFlags_DefaultOpen))
		{
			continue;
		}
		ImGui::PushID(category);
		if (ImGui::BeginTable("##rules", 3, ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_NoSavedSettings))
		{
			ImGui::TableSetupColumn("Override", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFrameHeight());
			ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthStretch);
			ImGui::TableSetupColumn("Policy", ImGuiTableColumnFlags_WidthFixed, ImMin(pickerWidth, width * .48f));
			for (int row = 0; row < count; ++row)
			{
				changed |= DrawApprovalRow(*matches[row], settings);
			}
			ImGui::EndTable();
		}
		ImGui::PopID();
	}
	ImGui::PopID();
	if (!found)
	{
		ImGui::TextDisabled("No matching approvals");
	}
	ImGui::Spacing();
	ImGui::TextWrapped(
		"Applies to all projects. Automatic can discard unsaved work, run project code and send paid image requests. Window permissions still apply.");
	if (ImGui::Button("Reset approvals"))
	{
		ImGui::OpenPopup("Reset approvals?");
	}
	if (ImGui::BeginPopupModal("Reset approvals?", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
	{
		ImGui::TextUnformatted("Set Global to Automatic and clear all saved overrides?");
		if (ImGui::Button("Reset"))
		{
			settings = {};
			changed = true;
			approvalSearch.clear();
			approvalPolicy = 0;
			approvalCategory = 0;
			overriddenOnly = false;
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if (ImGui::Button("Cancel"))
		{
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
	if (changed)
	{
		permissionError = ai.SetApprovals(std::move(settings));
	}
	Status(permissionError, EditorTheme::Error);
}

void EmberSettings::DrawPermissions(ModuleAI& ai)
{
	ImGui::TextWrapped("Choose which windows Ember can use, open, close or capture across all projects and providers. "
					   "During tasks, Ember can send screenshots of permitted windows to the active model without another prompt.");
	ImGui::TextDisabled("Only you can change permissions. API keys are never shared with the model.");
	Ember::Permissions grants = ai.GetPermissions();
	for (Ember::WindowGroup group : windowGroups)
	{
		ImGui::PushID(group.title);
		ImGui::Spacing();
		bool all = (grants & group.members) == group.members;
		ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, !all && (grants & group.members));
		if (ImGui::Checkbox("##all", &all))
		{
			grants = all ? grants | group.members : grants & ~group.members;
		}
		ImGui::PopItemFlag();
		ImGui::SetItemTooltip("Toggle all windows in %s", group.title);
		ImGui::SameLine();
		if (ImGui::TreeNodeEx(group.title, ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth))
		{
			for (Ember::Panel panel : panels)
			{
				if (group.members & panel.bit)
					ImGui::CheckboxFlags(panel.title, &grants, panel.bit);
			}
			ImGui::TreePop();
		}
		ImGui::PopID();
	}
	ImGui::Spacing();
	if (ImGui::Button("Reset to defaults"))
		grants = Access::defaults;
	if (grants != ai.GetPermissions())
		permissionError = ai.SetPermissions(grants);
	Status(permissionError, EditorTheme::Error);
}

void EmberSettings::Draw(ModuleAI& ai)
{
	// Chat can change the active profile and model while Configuration is closed.
	// Keep an unsaved edit (including a replacement key) bound to its original profile.
	const Ember::Profile* active = ai.Active();
	const std::string activeId = active ? active->id : "";
	if (!loaded || (!dirty && lastActive != activeId))
		Load(active);
	if (!draft.id.empty())
	{
		const std::vector<Ember::Profile>::const_iterator it = std::ranges::find(ai.Profiles(), draft.id, &Profile::id);
		if (it != ai.Profiles().end())
		{
			if (SameConnection(draft, *it))
			{
				if (draft.model == savedProfile.model)
					draft.model = it->model;
				if (draft.modelEfforts == savedProfile.modelEfforts)
					draft.modelEfforts = it->modelEfforts;
				draft.rejectedEfforts = it->rejectedEfforts;
				draft.discoveryFailed = it->discoveryFailed;
				if (!key[0] && !clearKey && !test)
				{
					draft.models = it->models;
					draft.RestoreEffort();
				}
			}
			if (draft.temperature == savedProfile.temperature)
				draft.temperature = it->temperature;
			savedProfile = *it;
		}
	}
	Status(ai.Warning(), EditorTheme::Warning);
	DrawProfiles(ai);
	DrawConnection(ai);
	DrawModel();
	DrawAdvanced();

	ImGui::Spacing();
	ImGui::BeginDisabled(!dirty || bool(login) || claudeLogin);
	if (ImGui::Button("Save profile"))
	{
		// The chat's context panel can change thresholds while this page holds a draft.
		const std::vector<Ember::Profile>::const_iterator saved = std::ranges::find(ai.Profiles(), draft.id, &Profile::id);
		if (saved != ai.Profiles().end())
			draft.compactAt = saved->compactAt;
		error = ai.Save(draft, key, clearKey && !key[0]);
		if (error.empty())
		{
			savedProfile = draft;
			ClearInput();
			dirty = clearKey = false;
		}
	}
	Beside("Discard");
	if (ImGui::Button("Discard"))
	{
		const std::vector<Ember::Profile>& profiles = ai.Profiles();
		std::vector<Ember::Profile>::const_iterator it = std::find_if(profiles.begin(), profiles.end(), [this](const Profile& p)
		{
			return p.id == draft.id;
		});
		Load(it != profiles.end() ? &*it : ai.Active());
	}
	ImGui::EndDisabled();
	Status(error, EditorTheme::Error);
	if (error.empty() && dirty)
		ImGui::TextDisabled("Unsaved profile changes");
	lastActive = ai.Active() ? ai.Active()->id : "";
}
