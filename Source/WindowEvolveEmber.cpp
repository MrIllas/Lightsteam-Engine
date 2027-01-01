#include "WindowEvolveEmber.h"
#include "NumberField.h"
#include "Application.h"
#include "ModuleEditor.h"
#include "ModuleScene.h"
#include "WindowAIChat.h"
#include "EmberPracticeLog.h"
#include "EditorTheme.h"
#include "EmberChat.h"
#include "EmberPricing.h"
#include "EmberProtocol.h"
#include "GameConfig.h"
#include <ImGui/imgui.h>
#include <ImGui/imgui_internal.h>
#include <misc/cpp/imgui_stdlib.h>
#include <algorithm>
#include <ctime>
#include <format>

using namespace Ember;

namespace
{
	constexpr uint64_t typicalTokens = 72000; // Median of a normal editor request.
	constexpr int listRows = 8;
	constexpr int mostTries = 20;

	void Wrapped(const std::string& text)
	{
		ImGui::PushTextWrapPos(0);
		ImGui::TextUnformatted(text.data(), text.data() + text.size());
		ImGui::PopTextWrapPos();
	}

	void Colored(const std::string& text, ImVec4 color)
	{
		if (text.empty())
		{
			return;
		}
		ImGui::PushStyleColor(ImGuiCol_Text, color);
		Wrapped(text);
		ImGui::PopStyleColor();
	}

	std::string FirstLine(const std::string& text)
	{
		std::string line = text.substr(0, text.find_first_of("\r\n"));
		constexpr size_t limit = 100;
		if (line.size() <= limit)
		{
			return line;
		}
		size_t end = limit;
		while (end && (line[end] & 0xC0) == 0x80)
		{
			--end;
		}
		return line.substr(0, end) + "...";
	}

	std::string DateLabel(std::time_t time)
	{
		std::tm local{};
		char text[32]{};
		if (!time || localtime_s(&local, &time))
		{
			return {};
		}
		std::strftime(text, sizeof(text), "%Y-%m-%d %H:%M", &local);
		return text;
	}

	std::string ScoreLabel(const std::optional<double>& score)
	{
		return score ? std::format("{:.0f}", *score) : "-";
	}

	const Profile* FindProfile(const ModuleAI& ai, const std::string& id)
	{
		const std::vector<Ember::Profile>::const_iterator it = std::ranges::find(ai.Profiles(), id, &Profile::id);
		return it == ai.Profiles().end() ? nullptr : &*it;
	}

	std::string PracticePlans(const Profile* target, const Profile* coach)
	{
		const auto uses = [&](Provider provider)
		{
			return (target && target->provider == provider) || (coach && coach->provider == provider);
		};
		const bool chatGPT = uses(Provider::ChatGPT);
		const bool claude = uses(Provider::ClaudeCode);
		if (chatGPT && claude)
			return "ChatGPT and Claude Code";
		if (chatGPT)
			return "ChatGPT";
		if (claude)
			return "Claude Code";
		return {};
	}

	std::string CurrentEffort(const Profile& profile, const std::optional<std::string>& chosen, bool automatic)
	{
		std::string effort = chosen.value_or(profile.reasoning);
		const bool level = !effort.empty() && effort != "default";
		// The model of a profile can change in the chat after the choice.
		if (level && !std::ranges::contains(ReasoningOptions(profile), effort))
		{
			effort = profile.reasoning;
		}
		return effort.empty() && !automatic ? "default" : effort;
	}

	void DrawEffort(const Profile* profile, std::optional<std::string>& chosen, bool automatic)
	{
		const std::vector<std::string> levels = profile ? ReasoningOptions(*profile) : std::vector<std::string>{};
		const std::string current = levels.empty() ? std::string() : CurrentEffort(*profile, chosen, automatic);
		const std::string text = "Effort: " + (levels.empty() ? EffortPreview(profile) : EffortLabel(current));
		ImGui::BeginDisabled(levels.empty());
		if (ImGui::BeginCombo("##effort", text.c_str()))
		{
			auto select = [&](const std::string& value)
			{
				if (ImGui::Selectable(EffortLabel(value).c_str(), current == value))
				{
					chosen = value;
				}
			};
			if (automatic)
			{
				select("");
			}
			select("default");
			for (const std::string& level : levels)
			{
				select(level);
			}
			ImGui::EndCombo();
		}
		ImGui::EndDisabled();
		if (!ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
		{
			return;
		}
		if (levels.empty())
		{
			ImGui::SetTooltip("No reasoning effort levels are known for this model.");
		}
		else
		{
			ImGui::SetTooltip("Reasoning effort during practice. The chat keeps its own.");
		}
	}

	void DrawText(const char* label, const std::string& text)
	{
		if (text.empty())
		{
			return;
		}
		ImGui::TextDisabled("%s", label);
		Wrapped(text);
	}

	bool BeginList(const char* id, size_t rows)
	{
		const float height = ImGui::GetFrameHeightWithSpacing() * std::min<size_t>(rows, listRows) + ImGui::GetStyle().WindowPadding.y * 2;
		return ImGui::BeginChild(id, {0, height}, ImGuiChildFlags_Borders);
	}

	void DrawChoice(size_t index, const std::string& label, std::set<size_t>& chosen)
	{
		bool enabled = chosen.contains(index);
		ImGui::PushID(int(index));
		if (ImGui::Checkbox("##choice", &enabled))
		{
			if (enabled)
			{
				chosen.insert(index);
			}
			else
			{
				chosen.erase(index);
			}
		}
		ImGui::SameLine();
		ImGui::TextUnformatted(label.c_str());
		ImGui::PopID();
	}

	void DrawAllButtons(size_t count, std::set<size_t>& chosen)
	{
		if (ImGui::SmallButton("Select all"))
		{
			for (size_t i = 0; i < count; ++i)
			{
				chosen.insert(i);
			}
		}
		ImGui::SameLine();
		if (ImGui::SmallButton("Select none"))
		{
			chosen.clear();
		}
	}
}

WindowEvolveEmber::WindowEvolveEmber(Application& app, Ember::EvolveEmber& evolveEmber)
	: app(app), ai(*app.editor->ai), evolveEmber(evolveEmber), vault(app.editor->GetChat().Vault())
{
	name = Title;
}

void WindowEvolveEmber::OpenLog(const std::string& path)
{
	app.editor->OpenDocument(path);
}

const char* WindowEvolveEmber::SettingsKey() const
{
	return "EvolveEmber";
}

void WindowEvolveEmber::Update()
{
	if (BeginWindow())
	{
		Draw();
	}
	ImGui::End();
}

void WindowEvolveEmber::Load()
{
	loaded = true;
	chats = FindChatMessages(vault);
	chosenChats.clear();
	try
	{
		bundled = ReadBundledTasks(Json::parse(GameFiles::Read(GameFiles::Binaries() / "Resources/Defaults/ember-tasks.json")));
	}
	catch (const std::exception&)
	{
		bundled.clear();
		error = "The bundled tasks could not be loaded. Reinstall or rebuild the engine.";
	}
	chosenBundled.clear();
	if (!FindProfile(ai, profile))
	{
		profile = ai.Active() ? ai.Active()->id : "";
	}
	if (!FindProfile(ai, judge))
	{
		judge = profile;
	}
}

void WindowEvolveEmber::Draw()
{
	if (!loaded)
	{
		Load();
	}
	Wrapped("Ember repeats requests in a hidden copy of this project, tries changes to its own instructions and settings, and keeps what "
			"scores better. The AI model itself never changes, and nothing is applied until you choose Apply.");
	DrawActive();
	if (evolveEmber.Running())
	{
		DrawProgress();
	}
	else
	{
		DrawSetup();
	}
	Colored(error, EditorTheme::Error);
	Colored(notice, EditorTheme::Success);
	if (!evolveEmber.Report().candidates.empty())
	{
		DrawResults();
	}
}

void WindowEvolveEmber::DrawActive()
{
	const Ember::Profile* target = FindProfile(ai, profile);
	const Ember::Harness* tuning = target ? ai.FindHarness(*target) : nullptr;
	if (!tuning)
	{
		return;
	}
	ImGui::SeparatorText("Applied improvements");
	Wrapped(std::format("{} ({}) uses these changes in every project.", target->ModelName(), ProviderName(target->provider)));
	for (const Ember::HarnessChange& change : CompareHarness({}, *tuning))
	{
		if (!ImGui::TreeNode(change.part.c_str()))
		{
			continue;
		}
		Wrapped(change.after.empty() ? "Empty" : change.after);
		ImGui::TreePop();
	}
	ImGui::BeginDisabled(evolveEmber.Running());
	if (ImGui::Button("Remove improvements"))
	{
		error = ai.SetHarness(*target, nullptr);
		notice = error.empty() ? "Removed. Ember uses its original instructions and settings again." : "";
	}
	ImGui::EndDisabled();
}

bool WindowEvolveEmber::DrawProfile(const char* label, std::string& id, std::optional<std::string>& selectedEffort, bool automatic)
{
	const Ember::Profile* current = FindProfile(ai, id);
	const auto describe = [](const Profile& item)
	{
		std::string text = item.name + " - " + (item.model.empty() ? "no model" : item.ModelName());
		if (UsesPlan(item.provider))
			text += std::format(" ({} plan)", ProviderName(item.provider));
		else if (PracticeUsesApi(&item))
			text += " (API key)";
		return text;
	};
	const std::string text = current ? describe(*current) : std::string("Choose a profile");
	bool changed = false;
	ImGui::TextUnformatted(label);
	ImGui::PushID(label);
	const float width = ImGui::GetContentRegionAvail().x;
	const float effortWidth = std::min(ImGui::GetFontSize() * 14, width * .4f);
	ImGui::SetNextItemWidth(width - effortWidth - ImGui::GetStyle().ItemSpacing.x);
	if (ImGui::BeginCombo("##profile", text.c_str()))
	{
		for (const Ember::Profile& item : ai.Profiles())
		{
			ImGui::PushID(item.id.c_str());
			if (ImGui::Selectable(describe(item).c_str(), item.id == id))
			{
				id = item.id;
				selectedEffort.reset();
				changed = true;
			}
			ImGui::PopID();
		}
		ImGui::EndCombo();
	}
	ImGui::SameLine();
	ImGui::SetNextItemWidth(effortWidth);
	DrawEffort(FindProfile(ai, id), selectedEffort, automatic);
	ImGui::PopID();
	return changed;
}

void WindowEvolveEmber::DrawSetup()
{
	ImGui::SeparatorText("New practice");
	const bool same = profile == judge;
	if (DrawProfile("Model to improve", profile, effort, true) && same)
	{
		judge = profile;
		judgeEffort.reset();
	}
	DrawProfile("Model that suggests changes and scores results", judge, judgeEffort, false);
	ImGui::Spacing();
	Wrapped(std::format("Requests to practise ({} chosen)", Chosen()));
	DrawChats();
	DrawTyped();
	DrawBundled();
	DrawLimits();
	DrawStart();
}

void WindowEvolveEmber::DrawChats()
{
	const std::string label = std::format("From your chats ({} of {})###chats", chosenChats.size(), chats.size());
	if (!ImGui::TreeNodeEx(label.c_str(), ImGuiTreeNodeFlags_DefaultOpen))
	{
		return;
	}
	if (ImGui::SmallButton("Refresh"))
	{
		chats = FindChatMessages(vault);
		chosenChats.clear();
	}
	if (chats.empty())
	{
		Wrapped("No repeatable messages in this project yet. Messages with images or attached files cannot be repeated.");
	}
	else
	{
		ImGui::SameLine();
		DrawAllButtons(chats.size(), chosenChats);
		if (BeginList("##chatList", chats.size()))
		{
			for (size_t i = 0; i < chats.size(); ++i)
			{
				DrawChoice(i, FirstLine(chats[i].request), chosenChats);
				ImGui::SetItemTooltip(
					"%s\n%s   %s tokens", DateLabel(chats[i].sent).c_str(), chats[i].model.c_str(), TokenCount(chats[i].tokens).c_str());
			}
		}
		ImGui::EndChild();
	}
	ImGui::TreePop();
}

void WindowEvolveEmber::DrawTyped()
{
	const std::ptrdiff_t chosen = std::ranges::count(typed, true, &TypedRequest::chosen);
	const std::string label = std::format("Your own requests ({} of {})###typed", chosen, typed.size());
	if (!ImGui::TreeNodeEx(label.c_str(), ImGuiTreeNodeFlags_DefaultOpen))
	{
		return;
	}
	ImGui::SetNextItemWidth(-1);
	ImGui::InputTextMultiline("##draft", &draft, {-1, ImGui::GetTextLineHeight() * 3.5f}, ImGuiInputTextFlags_WordWrap);
	const bool empty = draft.find_first_not_of(" \t\r\n") == draft.npos;
	ImGui::BeginDisabled(empty);
	if (ImGui::Button("Add request"))
	{
		typed.push_back({std::exchange(draft, {})});
	}
	ImGui::EndDisabled();
	for (size_t i = 0; i < typed.size(); ++i)
	{
		ImGui::PushID(int(i));
		ImGui::Checkbox("##choice", &typed[i].chosen);
		ImGui::SameLine();
		const bool remove = ImGui::SmallButton("Remove");
		ImGui::SameLine();
		ImGui::TextUnformatted(FirstLine(typed[i].text).c_str());
		ImGui::SetItemTooltip("%s", typed[i].text.c_str());
		ImGui::PopID();
		if (remove)
		{
			typed.erase(typed.begin() + i);
			break;
		}
	}
	ImGui::TreePop();
}

void WindowEvolveEmber::DrawBundled()
{
	const std::string label = std::format("Lightsteam tasks with automatic checks ({} of {})###bundled", chosenBundled.size(), bundled.size());
	if (!ImGui::TreeNodeEx(label.c_str()))
	{
		return;
	}
	DrawAllButtons(bundled.size(), chosenBundled);
	for (size_t i = 0; i < bundled.size(); ++i)
	{
		DrawChoice(i, bundled[i].title, chosenBundled);
		ImGui::SetItemTooltip("%s", bundled[i].request.c_str());
	}
	ImGui::TreePop();
}

size_t WindowEvolveEmber::Chosen() const
{
	return chosenChats.size() + std::ranges::count(typed, true, &TypedRequest::chosen) + chosenBundled.size();
}

void WindowEvolveEmber::DrawLimits()
{
	ImGui::Spacing();
	ImGui::Checkbox("Allow delegation during practice", &delegation);
	ImGui::SetItemTooltip(
		"Workers use the model and effort being tested. Their usage counts toward the practice budget. All editors share the worker limit, with priority for live work.");
	if (delegation && ai.skills.concurrency == 0)
	{
		Wrapped("Delegation is disabled under Configuration > Ember > Sub-agents.");
	}
	ImGui::SetNextItemWidth(ImGui::GetFontSize() * 10);
	ImGui::InputInt("Tries per request", &repeats);
	ImGui::SetItemTooltip(
		"How often Ember repeats each request with each version of its instructions. More tries give steadier scores and cost more.");
	repeats = std::clamp(repeats, 1, mostTries);
	ImGui::SetNextItemWidth(ImGui::GetFontSize() * 10);
	ImGui::InputInt("Changes to try", &suggestions);
	ImGui::SetItemTooltip("How many different improvements Ember tests, one after another.");
	suggestions = std::clamp(suggestions, 1, mostTries);
	ImGui::SetNextItemWidth(ImGui::GetFontSize() * 10);
	ImGui::InputFloat("Token limit (millions)", &millionTokens, 0, 0, "%.1f");
	millionTokens = std::clamp(millionTokens, .1f, 1000.f);
	const Ember::PracticeEstimate estimate = EstimatePractice(BuildOptions());
	const Ember::Profile* target = FindProfile(ai, profile);
	const Ember::Profile* coach = FindProfile(ai, judge);
	const bool api = PracticeUsesApi(target) || PracticeUsesApi(coach);
	const std::string plans = PracticePlans(target, coach);
	if (api)
	{
		ImGui::SetNextItemWidth(ImGui::GetFontSize() * 10);
		ImGui::InputNumber("API cost limit (USD, 0 for none)", &costLimit);
		costLimit = std::clamp(costLimit, 0.f, 10000.f);
	}
	if (!estimate.runs)
	{
		return;
	}
	std::string text = std::format("About {} runs and {} tokens including final review", estimate.runs, TokenCount(estimate.tokens));
	if (api && !plans.empty())
	{
		text += ". The dollar limit covers only API requests with known prices";
	}
	else if (estimate.cost)
	{
		text += ", around " + FormatCost(*estimate.cost);
	}
	else if (api)
	{
		text += ". The price of this model is unknown, so only the token limit applies";
	}
	Wrapped(text + ".");
	if (estimate.tokens > uint64_t(millionTokens * 1e6))
	{
		Colored(
			"This is more than the token limit. Ember will try fewer changes or stop early and keep the results so far.", EditorTheme::Warning);
	}
}

EvolveEmberOptions WindowEvolveEmber::BuildOptions() const
{
	EvolveEmberOptions options;
	options.profile = profile;
	options.delegation = delegation;
	options.judge = judge;
	options.suggestions = suggestions;
	options.repeats = repeats;
	options.tokenLimit = uint64_t(double(millionTokens) * 1e6);
	options.tasks.resize(Chosen());

	uint64_t tokens = 0;
	size_t counted = 0;
	for (const Ember::ChatMessage& chat : chats)
	{
		if (!chat.tokens)
		{
			continue;
		}
		tokens += chat.tokens;
		++counted;
	}
	options.tokensPerRun = counted ? tokens / counted : typicalTokens;

	const Ember::Profile* target = FindProfile(ai, profile);
	const Ember::Profile* coach = FindProfile(ai, judge);
	if (target)
	{
		options.effort = CurrentEffort(*target, effort, true);
	}
	if (coach)
	{
		options.judgeEffort = CurrentEffort(*coach, judgeEffort, false);
	}
	if (PracticeUsesApi(target) || PracticeUsesApi(coach))
	{
		options.costLimit = costLimit;
	}
	if (!PracticeUsesApi(target))
	{
		return options;
	}
	const std::shared_ptr<const Ember::PriceList> prices = ai.Prices(target->provider);
	if (!prices || !prices->contains(target->model))
	{
		return options;
	}
	// Editor requests are mostly input. Cached input costs less, so this is a high guess.
	const Ember::Rates& rates = prices->at(target->model).base;
	options.costPerRun = options.tokensPerRun * (rates.input * .95 + rates.output * .05) / 1e6;
	return options;
}

std::string WindowEvolveEmber::PrivacyWarning() const
{
	if (chosenChats.empty())
	{
		return {};
	}
	std::set<std::string> providers;
	for (const Ember::Profile* target : {FindProfile(ai, profile), FindProfile(ai, judge)})
	{
		if (!target || Local(target->provider))
		{
			continue;
		}
		const bool known = std::ranges::all_of(chosenChats, [&](size_t index)
		{
			return std::ranges::any_of(ai.Profiles(), [&](const Profile& item)
			{
				return item.provider == target->provider && item.ModelName() == chats[index].model;
			});
		});
		if (!known)
		{
			providers.insert(ProviderName(target->provider));
		}
	}
	if (providers.empty())
	{
		return {};
	}
	std::string names;
	for (const std::string& provider : providers)
	{
		names += (names.empty() ? "" : " and ") + provider;
	}
	return "Some chosen chats used another provider. Their messages, results and project files will be sent to " + names + ".";
}

std::vector<TrialTask> WindowEvolveEmber::BuildTasks() const
{
	std::vector<TrialTask> tasks;
	for (const size_t index : chosenChats)
	{
		tasks.push_back(LoadChatTask(vault, chats[index]));
	}
	for (const WindowEvolveEmber::TypedRequest& item : typed)
	{
		if (!item.chosen)
		{
			continue;
		}
		TrialTask task;
		task.title = task.request = item.text;
		task.source = TrialSource::Typed;
		task.autoTesting = ai.AutoTesting();
		tasks.push_back(std::move(task));
	}
	for (const size_t index : chosenBundled)
	{
		tasks.push_back(bundled[index]);
		tasks.back().autoTesting = ai.AutoTesting();
	}
	return tasks;
}

void WindowEvolveEmber::StartPractice()
{
	notice.clear();
	try
	{
		Ember::EvolveEmberOptions options = BuildOptions();
		options.tasks = BuildTasks();
		error = evolveEmber.Start(std::move(options), fs::current_path(), app.scene->Path(true));
		selected = 0;
	}
	catch (const std::exception& e)
	{
		error = e.what();
	}
}

void WindowEvolveEmber::DrawStart()
{
	Colored(PrivacyWarning(), EditorTheme::Warning);
	const std::string plans = PracticePlans(FindProfile(ai, profile), FindProfile(ai, judge));
	if (!plans.empty())
	{
		Wrapped("Starting practice authorizes background requests through " + plans +
			" until practice ends or you stop it. Plan limits and any enabled usage credits apply, even when this window is closed.");
	}
	ImGui::BeginDisabled(!Chosen() || !ai.IsEnabled() || !FindProfile(ai, profile) || !FindProfile(ai, judge));
	if (ImGui::Button("Start practice"))
	{
		StartPractice();
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	ImGui::TextDisabled("Uses the saved files of this project.");
}

void WindowEvolveEmber::DrawProgress()
{
	ImGui::SeparatorText("Practice");
	Wrapped(evolveEmber.Status());
	const std::string plans = PracticePlans(&evolveEmber.Tuned(), &evolveEmber.Coach());
	if (!plans.empty())
		Wrapped("Requests count toward " + plans + " limits and may use enabled credits.");
	const std::pair<int, int> finishedPair = evolveEmber.Progress();
	const int& finished = finishedPair.first;
	const int& planned = finishedPair.second;
	const std::string label = std::format("{} of {} runs", finished, planned);
	if (planned)
	{
		ImGui::ProgressBar(float(finished) / planned, {-1, 0}, label.c_str());
	}
	const Ember::Usage& spent = evolveEmber.Spent();
	std::string text = TokenCount(spent.total) + " of " + TokenCount(evolveEmber.Options().tokenLimit) + " tokens";
	if (spent.cost)
	{
		text += ", " + FormatCost(*spent.cost);
	}
	Wrapped(text);
	ImGui::BeginDisabled(evolveEmber.Stopping() || evolveEmber.GetPhase() == EvolveEmber::Phase::Saving);
	if (ImGui::Button("Stop"))
	{
		evolveEmber.Stop();
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	ImGui::TextDisabled("Closing the editor also ends the practice.");
}

void WindowEvolveEmber::DrawResults()
{
	const Ember::PracticeReport& report = evolveEmber.Report();
	ImGui::SeparatorText("Results");
	if (!evolveEmber.Running())
	{
		Wrapped(evolveEmber.Status());
		const Ember::Usage& spent = evolveEmber.Spent();
		ImGui::TextDisabled("%s tokens%s", TokenCount(spent.total).c_str(), spent.cost ? (", " + FormatCost(*spent.cost)).c_str() : "");
		if (report.LowConfidence())
		{
			Colored("Low confidence: fewer than 12 usable requests, or fewer than 3 of your own.", EditorTheme::Warning);
		}
		if (!report.HoldsBack())
		{
			Colored("One request cannot be confirmed on another one. An improvement may only help this request.", EditorTheme::Warning);
		}
	}
	if (!evolveEmber.SavedFolder().empty())
	{
		Wrapped("What Ember made in each finished run is in " + evolveEmber.SavedFolder() +
			". Open the scene of a run from the Library to inspect and play it.");
	}
	Colored(evolveEmber.SavedNotes(), EditorTheme::Warning);
	if (!evolveEmber.Running() && !evolveEmber.FinalPatch().empty())
	{
		if (!evolveEmber.FinalPath().empty() && ImGui::Button("Open Final Evaluation"))
		{
			OpenLog(evolveEmber.FinalPath());
		}
		if (ImGui::Button("Regenerate Final Evaluation"))
		{
			evolveEmber.Regenerate();
		}
		ImGui::SetItemTooltip("Uses %s and the remaining practice budget.", evolveEmber.Coach().name.c_str());
		if (ImGui::CollapsingHeader("Final Evaluation", ImGuiTreeNodeFlags_DefaultOpen))
		{
			if (ImGui::BeginChild("##evaluation", {0, ImGui::GetFontSize() * 18}, ImGuiChildFlags_Borders))
			{
				DrawPatch(evolveEmber.FinalPatch());
			}
			ImGui::EndChild();
		}
	}
	DrawHarnesses();
	selected = std::min(selected, report.candidates.size() - 1);
	const Ember::HarnessCandidate& candidate = report.candidates[selected];
	ImGui::PushID(int(selected));
	if (selected)
	{
		Wrapped(candidate.idea);
		DrawChanges(selected);
		if (!evolveEmber.Running())
		{
			DrawApply(selected);
		}
	}
	DrawScores(selected);
	ImGui::PopID();
}

void WindowEvolveEmber::DrawHarnesses()
{
	const Ember::PracticeReport& report = evolveEmber.Report();
	const size_t best = report.Best();
	if (!ImGui::BeginTable("##harnesses", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_BordersInnerH))
	{
		return;
	}
	for (const char* column : {"Harness", "Practice score", "Held-back score", "Tokens per run"})
	{
		ImGui::TableSetupColumn(column);
	}
	ImGui::TableHeadersRow();
	for (size_t i = 0; i < report.candidates.size(); ++i)
	{
		const Ember::HarnessComparison practice = report.Compare(0, i, false);
		const Ember::HarnessComparison final = report.Compare(0, i, true);
		std::string label = i ? std::format("Suggestion {}", i) : std::string("Current");
		if (i && i == best)
		{
			label += " (best)";
		}
		ImGui::TableNextColumn();
		if (ImGui::Selectable((label + "###harness" + std::to_string(i)).c_str(), selected == i, ImGuiSelectableFlags_SpanAllColumns))
		{
			selected = i;
		}
		ImGui::TableNextColumn();
		ImGui::TextUnformatted(practice.requests ? ScoreLabel(practice.after).c_str() : "-");
		ImGui::TableNextColumn();
		ImGui::TextUnformatted(final.requests ? ScoreLabel(final.after).c_str() : "-");
		ImGui::TableNextColumn();
		ImGui::TextUnformatted(practice.requests ? TokenCount(uint64_t(practice.tokensAfter)).c_str() : "-");
	}
	ImGui::EndTable();
}

void WindowEvolveEmber::DrawChanges(size_t candidate)
{
	const Ember::PracticeReport& report = evolveEmber.Report();
	for (const Ember::HarnessChange& change : CompareHarness(report.candidates.front().harness, report.candidates[candidate].harness))
	{
		if (!ImGui::TreeNodeEx((change.part + "###change" + change.part).c_str(), ImGuiTreeNodeFlags_DefaultOpen))
		{
			continue;
		}
		DrawText("Before", change.before.empty() ? "Empty" : change.before);
		DrawText("After", change.after.empty() ? "Empty" : change.after);
		ImGui::TreePop();
	}
}

void WindowEvolveEmber::DrawScores(size_t candidate)
{
	const Ember::PracticeReport& report = evolveEmber.Report();
	ImGui::TextDisabled("Open a request to review patch notes. Only result quality affects ranking. Edit scores after practice ends.");
	for (size_t task = 0; task < report.tasks.size(); ++task)
	{
		const Ember::PracticeTask& item = report.tasks[task];
		ImGui::PushID(int(task));
		if (!item.skipped.empty())
		{
			ImGui::TextDisabled("Skipped: %s", FirstLine(item.task.title).c_str());
			ImGui::SetItemTooltip("%s", item.skipped.c_str());
			ImGui::PopID();
			continue;
		}
		const std::map<uint64_t, std::vector<Ember::PracticeRun>>::const_iterator runs = report.candidates[candidate].runs.find(task);
		if (runs != report.candidates[candidate].runs.end())
		{
			const std::string label = std::format("{}   {}{}###task", ScoreLabel(report.Average(candidate, task)),
				item.heldBack ? "[held back] " : "", FirstLine(item.task.title));
			if (ImGui::TreeNode(label.c_str()))
			{
				DrawText("Request", item.task.request);
				for (size_t run = 0; run < runs->second.size(); ++run)
				{
					DrawRun(candidate, task, run);
				}
				ImGui::TreePop();
			}
		}
		ImGui::PopID();
	}
}

void WindowEvolveEmber::DrawRun(size_t candidate, size_t task, size_t index)
{
	const Ember::PracticeRun& run = evolveEmber.Report().candidates[candidate].runs.at(task)[index];
	ImGui::PushID(int(index));
	ImGui::Separator();
	const bool finished = run.result.status == TrialResult::Finished;
	if (!finished)
	{
		ImGui::TextDisabled("Run %d has no result yet.", int(index) + 1);
	}
	else
	{
		ImGui::AlignTextToFramePadding();
		ImGui::Text("Run %d", int(index) + 1);
		ImGui::BeginDisabled(evolveEmber.Running());
		const auto edit = [&](Metric metric, const char* label)
		{
			ImGui::PushID(label);
			const std::optional<double> rating = run.Score(metric);
			int value = int(rating.value_or(0) + .5);
			ImGui::SetNextItemWidth(ImGui::GetFontSize() * 4);
			if (rating)
			{
				if (ImGui::InputInt(label, &value, 0))
				{
					evolveEmber.SetScore(candidate, task, index, value, metric);
				}
			}
			else if (ImGui::SmallButton("Set score"))
			{
				ImGui::OpenPopup("Manual score");
			}
			ImGui::SetItemTooltip("0 to 100. Overrides only this category. Blank evidence is excluded from averages.");
			if (!rating)
			{
				ImGui::SameLine();
				ImGui::TextDisabled("%s  N/A", label);
				if (ImGui::BeginPopup("Manual score"))
				{
					if (ImGui::IsWindowAppearing())
					{
						manualScore = 0;
					}
					ImGui::InputInt(label, &manualScore, 0);
					if (ImGui::Button("Save"))
					{
						evolveEmber.SetScore(candidate, task, index, manualScore, metric);
						ImGui::CloseCurrentPopup();
					}
					ImGui::EndPopup();
				}
			}
			if (run.overrides.contains(metric))
			{
				ImGui::SameLine();
				if (ImGui::SmallButton("Reset"))
				{
					evolveEmber.SetScore(candidate, task, index, {}, metric);
				}
			}
			ImGui::PopID();
		};
		edit(Metric::AI, "AI performance");
		edit(Metric::Engine, "Engine capabilities");
		edit(Metric::Result, "Result quality");
		ImGui::EndDisabled();
		DrawPatch(RunPatch(run, Baseline(evolveEmber.Report(), candidate, task, index)));
		for (const std::string& failure : run.result.failures)
		{
			Colored(failure, EditorTheme::Warning);
		}
		DrawText("Answer", run.result.answer);
	}
	if (!run.log.empty())
	{
		if (ImGui::Button("Log"))
		{
			OpenLog(run.log);
		}
		ImGui::SetItemTooltip("Opens everything Ember did in this run in the Code Editor.\n%s", run.log.c_str());
	}
	ImGui::PopID();
}

void WindowEvolveEmber::DrawPatch(const std::string& text)
{
	preview.Begin();
	preview.Message(int(ImGui::GetID("##patch")), false, text);
	preview.End(false);
}

void WindowEvolveEmber::DrawApply(size_t candidate)
{
	const Ember::PracticeReport& report = evolveEmber.Report();
	const std::string blocker = report.Blocker(candidate);
	if (blocker.empty())
	{
		if (ImGui::Button("Apply"))
		{
			error = evolveEmber.Apply(candidate);
			notice = error.empty() ? "Applied to " + evolveEmber.Tuned().ModelName() + ". Remove it above at any time." : "";
		}
		return;
	}
	Wrapped("Cannot apply. " + blocker);
	const Ember::HarnessCandidate& item = report.candidates[candidate];
	const bool untested = item.practiced && !item.tested && report.Compare(0, candidate, false).Better();
	if (untested && ImGui::Button("Test on held-back requests"))
	{
		notice.clear();
		error = evolveEmber.TestHeldBack(candidate);
	}
}
