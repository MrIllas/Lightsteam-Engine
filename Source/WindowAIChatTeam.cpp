#define IMGUI_DEFINE_MATH_OPERATORS
#include "WindowAIChat.h"
#include "EditorTheme.h"
#include "EmberPricing.h"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <format>

namespace
{
	using namespace Ember;
	using Clock = std::chrono::steady_clock;

	constexpr float BarPadding = 8.f;
	constexpr float BarGap = 3.f;

	float MiniSize(float side)
	{
		return ImTrunc(side * .7f);
	}

	bool VisibleOnBar(const Worker& worker)
	{
		if (worker.status == "Queued" || worker.status == "Cancelled" || worker.status == "Closed") return false;
		if (worker.status != "Done") return true;
		return Clock::now() - worker.finished < std::chrono::milliseconds(1600);
	}

	bool NeedsAttention(const Worker& worker)
	{
		return worker.chat.Waiting() || worker.status == "Failed";
	}

	std::string WorkLabel(const Worker& worker)
	{
		if (!worker.Active() && worker.status != "Queued") return worker.status;
		if (worker.chat.Waiting()) return worker.chat.task && worker.chat.task->state == Checklist::Waiting ? "Waiting for your reply" : "Approval needed";
		if (worker.status == "Queued" && !worker.waitingFor.empty()) return "Waiting for " + worker.waitingFor;
		if (!worker.waitingFor.empty()) return worker.waitingFor;
		if (worker.chat.job) return worker.chat.job->GetActivity().Label(Clock::now());
		if (worker.chat.Busy())
		{
			const auto& plan = worker.chat.turns.back().plan;
			if (plan.Pending())
			{
				const auto& step = plan.steps[plan.next];
				if (!step.waitingFor.empty()) return step.waitingFor;
				auto label = step.action;
				std::ranges::replace(label, '_', ' ');
				if (step.action == "edit_code") label = "Editing";
				else if (step.action == "save_code") label = "Saving";
				else if (step.action == "read_code") label = "Reading";
				else if (step.action == "compile") label = "Compiling";
				else if (step.action == "play") label = "Testing gameplay";
				else if (!label.empty()) label[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(label[0])));
				if (step.args.contains("path") && step.args.at("path").is_string())
				{
					const auto& path = step.args.at("path").get_ref<const std::string&>();
					const auto slash = path.find_last_of("/\\");
					label += " " + (slash == path.npos ? path : path.substr(slash + 1));
				}
				return label;
			}
		}
		return worker.status;
	}

	std::string UsageLabel(const Worker& worker)
	{
		const auto& chat = worker.chat;
		auto elapsed = chat.elapsedMs;
		if (chat.job)
		{
			elapsed += std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - chat.job->GetActivity().started).count();
		}
		std::string text = FormatDuration(elapsed / 1000);
		text += std::format("   {} request{}", worker.requests, worker.requests == 1 ? "" : "s");
		if (chat.tokens) text += "   " + TokenCount(*chat.tokens) + (chat.partialUsage ? "+ tokens" : " tokens");
		const auto cost = chat.Cost();
		if (cost.total) text += "   " + FormatCost(*cost.total) + (cost.unpriced ? "+" : "");
		return text;
	}

	void Tooltip(const Worker& worker)
	{
		ImGui::BeginTooltip();
		ImGui::PushTextWrapPos(22 * ImGui::GetFontSize());
		ImGui::Text("%s   %s", worker.name.c_str(), worker.specialty.c_str());
		ImGui::TextDisabled("%s", worker.role.c_str());
		ImGui::Spacing();
		ImGui::TextUnformatted(worker.assignment.c_str());
		ImGui::TextColored(NeedsAttention(worker) ? EditorTheme::Warning : ImGui::GetStyleColorVec4(ImGuiCol_TextLink),
			"%s", WorkLabel(worker).c_str());
		if (worker.chat.task)
		{
			const auto& task = *worker.chat.task;
			ImGui::Text("%zu/%zu objectives", task.Done(), task.items.size());
		}
		ImGui::Separator();
		if (!worker.model.empty()) ImGui::TextUnformatted(worker.model.c_str());
		ImGui::TextDisabled("%s", UsageLabel(worker).c_str());
		ImGui::PopTextWrapPos();
		ImGui::EndTooltip();
	}

	void Caption(const std::string& value, ImVec2 pos, float width, ImGuiCol color)
	{
		if (width <= 0) return;
		ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(color));
		ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(), pos, pos + ImVec2(width, ImGui::GetFontSize()),
			pos.x + width, value.data(), value.data() + value.size(), nullptr);
		ImGui::PopStyleColor();
	}
}

void WindowAIChat::UpdateMascots()
{
	if (!ImGui::GetCurrentContext()) return;
	const auto& chat = chatSession.Current();
	const auto* team = chatSession.ActiveTeam();
	if (celebrationUntil > ImGui::GetTime() && !chat.Busy()) leadMascot.Update(chat, "Done");
	else leadMascot.Update(chat);
	if (!team || team->closed || team->workers.empty())
	{
		workerMascots.clear();
		return;
	}
	if (firstWorker != team->workers.front()->chat.id)
	{
		workerMascots.clear();
		firstWorker = team->workers.front()->chat.id;
	}
	for (const auto& member : team->workers)
	{
		auto& worker = *member;
		if (worker.status == "Closed" || worker.status == "Cancelled") workerMascots.erase(worker.chat.id);
		else workerMascots[worker.chat.id].Update(worker.chat, worker.status, worker.assignment);
	}
}

void WindowAIChat::ShowLead()
{
	inspectedTurn = std::string::npos;
	inspectedWorker.clear();
	inspectingHistory = false;
	showChanges = false;
	browser.visible = false;
	transcript.Reset();
	enabled = scroll = true;
}

void WindowAIChat::InspectWorker(const Ember::Team& team, const Ember::Worker& worker, bool changes)
{
	const auto& turns = chatSession.Current().turns;
	for (size_t i = turns.size(); i > 0; --i)
	{
		if (turns[i - 1].team.get() != &team) continue;
		inspectedTurn = i - 1;
		inspectedWorker = worker.name;
		inspectingHistory = team.closed || worker.status == "Closed";
		if (!team.closed && chatSession.ActiveTeam() == &team && NeedsApproval(worker.chat)) approvalName = worker.name;
		showChanges = changes;
		browser.visible = false;
		enabled = true;
		scroll = !changes;
		transcript.Reset();
		return;
	}
}

bool WindowAIChat::SendDraft()
{
	auto& chat = chatSession.Current();
	auto* team = chatSession.ActiveTeam();
	const auto* target = EmberComposer::Recipient(chat.draft, team);
	if (!target) return browser.Submit();
	if (target->image)
	{
		composer.error = "Image requests cannot receive follow-up messages. Ask Ember to revise the image.";
		return false;
	}
	if (!chat.attached.empty() || chat.image)
	{
		composer.error = "Send attachments and image requests to Ember. Remove them to message a worker.";
		return false;
	}
	const auto body = EmberComposer::MessageBody(chat.draft);
	if (team->closed || !chatSession.ControlWorker(target->name, "message", body))
	{
		composer.error = target->name + " is unavailable. Your draft was kept.";
		return false;
	}
	auto& recipient = team->Find(target->name)->chat;
	for (const auto& [token, reference] : chat.mentions)
	{
		if (body.contains(token)) recipient.mentions[token] = reference;
	}
	composer.error.clear();
	chat.draft.clear();
	if (chatSession.vault.Enabled()) chatSession.SaveVault();
	return true;
}

void WindowAIChat::WorkerControls(const Ember::Team& team, const Ember::Worker& worker, bool menu)
{
	const bool live = chatSession.ActiveTeam() == &team && !team.closed && worker.status != "Closed";
	bool first = true;
	auto button = [&](const char* title)
	{
		if (menu) return ImGui::MenuItem(title);
		const auto& style = ImGui::GetStyle();
		const auto width = ImGui::CalcTextSize(title).x + style.FramePadding.x * 2;
		if (!first && ImGui::GetItemRectMax().x + style.ItemSpacing.x + width <
			ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x) ImGui::SameLine();
		first = false;
		return ImGui::SmallButton(title);
	};
	auto inspect = [&](bool changes = false)
	{
		InspectWorker(team, worker, changes);
		if (menu) ImGui::SetWindowFocus(Title);
	};
	if (menu && button("Inspect")) inspect();
	if (live && worker.status != "Cancelled")
	{
		ImGui::BeginDisabled(worker.image);
		if (button(worker.chat.Waiting() && !NeedsApproval(worker.chat) ? "Reply" : "Message"))
		{
			inspect();
			auto& draft = chatSession.Current().draft;
			if (EmberComposer::Recipient(draft, &team)) draft = EmberComposer::MessageBody(draft);
			draft = "@" + worker.name + " " + draft;
			focus = true;
		}
		ImGui::EndDisabled();
		if (worker.image && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
			ImGui::SetTooltip("Ask Ember to revise an image request.");
	}
	if (button(!menu && showChanges ? "Activity" : "Show changes"))
	{
		inspect(menu || !showChanges);
	}
	if (!live) return;
	if (NeedsApproval(worker.chat) && button("Review approval"))
	{
		approvalName = worker.name;
		inspect();
	}
	auto command = [&](const char* title, const char* action)
	{
		if (!button(title)) return;
		if (!chatSession.ControlWorker(worker.name, action)) composer.error = worker.name + " cannot perform that action now.";
		else composer.error.clear();
	};
	const auto& task = chatSession.Current().task;
	const bool paused = task && task->state != Ember::Checklist::Running;
	ImGui::BeginDisabled(paused);
	if (worker.status == "Paused") command("Resume", "resume");
	else if (worker.status == "Failed" || worker.status == "Cancelled") command("Retry", "retry");
	else if (worker.status != "Done") command("Pause", "pause");
	ImGui::EndDisabled();
	if (paused && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
		ImGui::SetTooltip("Resume Ember's task first.");
	if (worker.status != "Cancelled" && worker.status != "Done") command("Cancel", "cancel");
}

void WindowAIChat::WorkerIcon(const Ember::Team& team, const Ember::Worker& worker, ImVec2 pos, float size)
{
	const auto identity = static_cast<unsigned>(worker.chat.id);
	const auto animation = workerMascots.find(worker.chat.id);
	if (chatSession.ActiveTeam() == &team && animation != workerMascots.end())
	{
		animation->second.Draw(pos, size, ai.skills.taskAnimations, identity);
	}
	else
	{
		Ember::Mascot past;
		past.Update(worker.chat, worker.status, worker.assignment);
		past.Draw(pos, size, ai.skills.taskAnimations, identity);
	}
}

void WindowAIChat::OpenTeamMember(const Ember::Team& team, const Ember::Worker& worker)
{
	if (ImGui::IsItemHovered()) Tooltip(worker);
	if (ImGui::BeginPopupContextItem("##workerMenu"))
	{
		WorkerControls(team, worker, true);
		ImGui::EndPopup();
	}
}

float WindowAIChat::ToolbarReserve(float side) const
{
	const Ember::Team* team = chatSession.ActiveTeam();
	float members = 0;
	if (team && !team->closed && ai.skills.showMiniEmbers)
	{
		for (const std::unique_ptr<Ember::Worker>& worker : team->workers)
		{
			if (VisibleOnBar(*worker)) members += MiniSize(side) + BarGap;
		}
	}
	if (!Working() && members == 0 && celebrationUntil <= ImGui::GetTime()) return 0;
	return ImMin(members + side + 2 * BarPadding, ImGui::GetWindowWidth() * .45f);
}

bool WindowAIChat::ToolbarNotice(ImVec2 pos, float width)
{
	const Ember::Conversation* pending = PendingRequest();
	std::string text = notice;
	if (pending)
	{
		text = pending->worker ? pending->worker->name : "Ember";
		const bool question = pending->task && pending->task->state == Ember::Checklist::Waiting;
		text += question ? " needs your reply" : " needs approval";
	}
	else if (noticeUntil <= ImGui::GetTime()) return false;
	if (text.empty() || width < 60) return false;

	const float font = ImGui::GetFontSize();
	width = ImMin(width, ImGui::CalcTextSize(text.c_str()).x);
	ImGui::SetCursorScreenPos(pos);
	const bool clicked = ImGui::InvisibleButton("##EmberNotice", {width, font}, ImGuiButtonFlags_EnableNav);
	if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
	Caption(text, pos, width, pending ? ImGuiCol_PlotHistogram : ImGuiCol_TextDisabled);
	if (clicked) OpenNotification();
	return clicked;
}

bool WindowAIChat::Toolbar(float side, const std::string& status)
{
	const Ember::Team* team = chatSession.ActiveTeam();
	std::vector<const Ember::Worker*> members;
	if (team && !team->closed && ai.skills.showMiniEmbers)
	{
		for (const std::unique_ptr<Ember::Worker>& worker : team->workers)
		{
			if (VisibleOnBar(*worker)) members.push_back(worker.get());
		}
	}

	const bool show = Working() || !members.empty() || celebrationUntil > ImGui::GetTime();
	const float mini = MiniSize(side);
	const float pitch = mini + BarGap;
	const float lead = ImGui::GetWindowPos().x + ImGui::GetWindowWidth() - BarPadding - side;
	const float center = ImGui::GetWindowPos().y + ImGui::GetWindowHeight() * .5f;
	const std::string maxCount = "+" + std::to_string(members.size());
	const float countWidth = ImMax(mini, ImGui::CalcTextSize(maxCount.c_str()).x + 8);
	if (!status.empty())
	{
		const ImVec2 at(ImGui::GetCursorScreenPos().x, center - ImGui::GetFontSize() * .5f);
		ImGui::SetCursorScreenPos(at);
		const float reserve = members.empty() ? 0.f : countWidth + BarGap;
		const float limit = ImMax(1.f, lead - at.x - reserve - 12);
		if (!show || ImGui::CalcTextSize(status.c_str()).x <= limit) ImGui::TextDisabled("%s", status.c_str());
		else
		{
			ImGui::Dummy({limit, ImGui::GetFontSize()});
			Caption(status, at, limit, ImGuiCol_TextDisabled);
			ImGui::SetItemTooltip("%s", status.c_str());
		}
	}
	const float left = ImGui::GetItemRectMax().x + BarPadding;
	const float room = lead - left - BarGap;
	const bool overflow = !members.empty() && room < pitch * float(members.size());
	size_t visible = members.size();
	if (overflow)
	{
		std::stable_partition(members.begin(), members.end(), [](const Ember::Worker* worker) { return NeedsAttention(*worker); });
		visible = size_t(ImMax(0.f, (room - countWidth - BarGap) / pitch));
	}
	float start = lead - pitch * float(visible);
	if (overflow) start -= countWidth + BarGap;

	const float noticeLeft = left + ImGui::GetFontSize();
	bool opened = ToolbarNotice({noticeLeft, center - ImGui::GetFontSize() * .5f}, start - noticeLeft - BarPadding);
	if (!show || lead < left) return opened;

	const ImVec2 pos(lead, center - side * .5f);
	ImGui::SetCursorScreenPos(pos);
	if (ImGui::InvisibleButton("##EmberWork", {side, side}))
	{
		ShowLead();
		opened = true;
	}
	leadMascot.Draw(pos, side, ai.skills.taskAnimations);
	if (ImGui::IsItemHovered())
	{
		const Ember::Conversation& chat = chatSession.Current();
		const std::string activity = LeadActivity();
		if (chat.task) ImGui::SetTooltip("%s   %zu/%zu\n%s", activity.c_str(), chat.task->Done(), chat.task->items.size(), chat.task->title.c_str());
		else ImGui::SetTooltip("%s", activity.c_str());
	}
	for (size_t i = 0; i < visible; ++i)
	{
		const Ember::Worker& worker = *members[i];
		const ImVec2 at(lead - pitch * float(i + 1), center - mini * .5f);
		ImGui::PushID(worker.name.c_str());
		ImGui::SetCursorScreenPos(at);
		if (ImGui::InvisibleButton("##mini", {mini, mini}))
		{
			InspectWorker(*team, worker);
			opened = true;
		}
		WorkerIcon(*team, worker, at, mini);
		OpenTeamMember(*team, worker);
		ImGui::PopID();
	}
	if (!overflow || start < left) return opened;

	ImGui::SetCursorScreenPos({start, center - mini * .5f});
	const std::string count = "+" + std::to_string(members.size() - visible);
	// The button is lower than usual. Without padding, its label stays centered.
	ImGui::PushStyleVarY(ImGuiStyleVar_FramePadding, 0.f);
	const bool more = ImGui::Button((count + "###moreWorkers").c_str(), {countWidth, mini});
	ImGui::PopStyleVar();
	if (more) ImGui::OpenPopup("##moreWorkersMenu");
	const auto drawOverflow = [&](bool menu)
	{
		for (size_t i = visible; i < members.size(); ++i)
		{
			const Ember::Worker& worker = *members[i];
			const ImVec2 at = ImGui::GetCursorScreenPos();
			ImGui::PushID(worker.name.c_str());
			const std::string label = worker.name + "  " + WorkLabel(worker);
			if (menu && ImGui::Selectable("##inspect", false, 0, {ImMax(12 * mini, ImGui::CalcTextSize(label.c_str()).x + pitch), mini}))
			{
				InspectWorker(*team, worker);
				opened = true;
			}
			else if (!menu) ImGui::Dummy({ImGui::CalcTextSize(label.c_str()).x + pitch, mini});
			WorkerIcon(*team, worker, at, mini);
			ImGui::GetWindowDrawList()->AddText(at + ImVec2(pitch, (mini - ImGui::GetFontSize()) * .5f),
				ImGui::GetColorU32(ImGuiCol_Text), label.c_str());
			if (menu) OpenTeamMember(*team, worker);
			ImGui::PopID();
		}
	};
	if (ImGui::BeginItemTooltip())
	{
		drawOverflow(false);
		ImGui::EndTooltip();
	}
	if (ImGui::BeginPopup("##moreWorkersMenu"))
	{
		drawOverflow(true);
		ImGui::EndPopup();
	}
	return opened;
}

void WindowAIChat::DrawTeam(const Ember::Team& team, const std::vector<const Ember::Worker*>& members, float height)
{
	if (ImGui::BeginChild("##team", {0, height}))
	{
		const auto active = std::ranges::count_if(members, &Ember::Worker::Active);
		const auto summary = std::format("Team   ·   {} of {} active", active, members.size());
		ImGui::SetNextItemOpen(!teamCollapsed);
		teamCollapsed = !ImGui::CollapsingHeader((summary + "###teamHeader").c_str());
		if (!teamCollapsed)
		{
			const auto em = ImGui::GetFontSize();
			const auto row = ImGui::GetFrameHeight();
			const auto y = (row - em) * .5f;
			if (!team.board.empty() && ImGui::TreeNode("Team notes"))
			{
				ImGui::TextWrapped("%s", team.board.c_str());
				ImGui::TreePop();
			}
			const auto lead = ImGui::GetCursorScreenPos();
			const auto width = ImMax(1.f, ImGui::GetContentRegionAvail().x);
			ImGui::Dummy({width, row});
			leadMascot.Draw(lead + ImVec2(0, y), em, ai.skills.taskAnimations);
			const auto leadLabel = "Ember   ·   Lead   " + LeadActivity();
			Caption(leadLabel, lead + ImVec2(em * 1.4f, y), width - em * 1.4f, ImGuiCol_Text);
			for (const auto* member : members)
			{
				const auto& worker = *member;
				ImGui::PushID(worker.name.c_str());
				const auto p = ImGui::GetCursorScreenPos();
				if (ImGui::Selectable("##worker", false, 0, {width, row})) InspectWorker(team, worker);
				WorkerIcon(team, worker, p + ImVec2(0, y), em);
				const auto detail = WorkLabel(worker);
				const auto right = ImMin(ImGui::CalcTextSize(detail.c_str()).x, width * .45f);
				const auto left = em * 1.4f;
				const auto title = worker.name + "   " + (worker.specialty.empty() ? worker.role : worker.specialty);
				Caption(title, p + ImVec2(left, y), width - right - left - em * .5f, ImGuiCol_Text);
				if (NeedsAttention(worker)) ImGui::PushStyleColor(ImGuiCol_TextDisabled, EditorTheme::Warning);
				Caption(detail, p + ImVec2(width - right, y), right, ImGuiCol_TextDisabled);
				if (NeedsAttention(worker)) ImGui::PopStyleColor();
				OpenTeamMember(team, worker);
				ImGui::PopID();
			}
		}
	}
	ImGui::EndChild();
}

void WindowAIChat::DrawTeamEvent(const Ember::Team& team, const Ember::TeamEvent& event, bool& toggled)
{
	const auto* worker = team.Find(event.name);
	std::string headline = event.text.substr(0, event.text.find('\n'));
	if (headline.size() > 84)
	{
		size_t end = 84;
		while ((headline[end] & 0xc0) == 0x80) --end;
		headline.resize(end);
		headline += "...";
	}
	ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
	const auto open = ImGui::TreeNodeEx("##event", ImGuiTreeNodeFlags_SpanAvailWidth, "%s   %s", event.name.c_str(), headline.c_str());
	ImGui::PopStyleColor();
	toggled |= ImGui::IsItemToggledOpen();
	if (open)
	{
		if (event.text != headline) ImGui::TextWrapped("%s", event.text.c_str());
		if (worker)
		{
			ImGui::TextWrapped("%s", worker->assignment.c_str());
			if (ImGui::SmallButton("Inspect")) InspectWorker(team, *worker);
			ImGui::SameLine();
			if (ImGui::SmallButton("Show changes")) InspectWorker(team, *worker, true);
		}
		ImGui::TreePop();
	}
}

void WindowAIChat::DrawWorker(const Ember::Team& team, const Ember::Worker& worker, float height)
{
	ImGui::PushID(int(inspectedTurn));
	ImGui::PushID(worker.name.c_str());
	if (ImGui::BeginChild("##workerPanel", {0, height}))
	{
		if (ImGui::SmallButton("< Ember"))
		{
			ShowLead();
			ImGui::EndChild();
			ImGui::PopID();
			ImGui::PopID();
			return;
		}
		ImGui::SameLine();
		const float side = ImGui::GetFrameHeight();
		const auto pos = ImGui::GetCursorScreenPos();
		ImGui::Dummy({side, side});
		WorkerIcon(team, worker, pos, side);
		if (ImGui::IsItemHovered()) Tooltip(worker);
		ImGui::SameLine();
		ImGui::TextWrapped("%s   %s", worker.name.c_str(), worker.specialty.c_str());
		WorkerControls(team, worker, false);
		if (!composer.error.empty()) ImGui::TextColored(EditorTheme::Error, "%s", composer.error.c_str());
		ImGui::Separator();
		if (ImGui::BeginChild(showChanges ? "##changes" : "##workerTranscript"))
		{
			const bool atBottom = ImGui::GetScrollMaxY() - ImGui::GetScrollY() <= 2.f;
			ImGui::TextWrapped("%s   ·   %s", worker.role.c_str(), WorkLabel(worker).c_str());
			if (!worker.model.empty()) ImGui::TextDisabled("%s", worker.model.c_str());
			ImGui::TextDisabled("%s", UsageLabel(worker).c_str());
			if (showChanges)
			{
				ImGui::SeparatorText("Changes");
				if (worker.changes.empty()) ImGui::TextDisabled("No recorded changes.");
				for (const auto& change : worker.changes) ImGui::TextWrapped("%s", change.c_str());
			}
			else
			{
				ImGui::SeparatorText("Assignment");
				ImGui::TextWrapped("%s", worker.assignment.c_str());
				if (!worker.criteria.empty()) ImGui::TextWrapped("%s", worker.criteria.c_str());
				for (const auto& dependency : worker.depends) ImGui::TextWrapped("Depends on %s", dependency.c_str());
				if (!worker.messages.empty() && ImGui::TreeNode("messages", "Messages (%zu)", worker.messages.size()))
				{
					for (const auto& message : worker.messages) ImGui::TextWrapped("%s", message.c_str());
					ImGui::TreePop();
				}
				const auto& chat = worker.chat;
				transcript.Begin();
				bool toggled = false;
				int index = 0;
				for (size_t i = 0; i < chat.turns.size(); ++i)
				{
					const auto& turn = chat.turns[i];
					ImGui::PushID(int(i));
					if (turn.messages.user != worker.assignment) transcript.Message(index++, true, turn.messages.user);
					browser.Cards(turn.attached);
					DrawReply(chat, i, index, toggled);
					DrawDocs(turn, toggled);
					browser.Cards(turn.generated);
					if (!turn.error.empty()) ImGui::TextWrapped("%s", turn.error.c_str());
					ImGui::PopID();
				}
				const auto selection = transcript.End();
				if (selection.action != EmberTranscript::Action::None)
				{
					chatSession.Quote(selection.text);
					focus = true;
				}
				if (!worker.report.empty() && (chat.turns.empty() || worker.report != chat.turns.back().messages.assistant))
				{
					ImGui::SeparatorText("Report");
					ImGui::TextWrapped("%s", worker.report.c_str());
				}
				if (scroll || (atBottom && !toggled && transcript.find.term.empty()))
				{
					ImGui::SetScrollHereY(1.f);
					scroll = false;
				}
			}
		}
		ImGui::EndChild();
	}
	ImGui::EndChild();
	ImGui::PopID();
	ImGui::PopID();
}
