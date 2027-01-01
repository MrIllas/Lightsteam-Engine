#define IMGUI_DEFINE_MATH_OPERATORS
#include "EmberComposer.h"
#include "ModuleAI.h"
#include "EmberProtocol.h"
#include "EditorTheme.h"
#include <ImGui/imgui_internal.h>
#include <misc/cpp/imgui_stdlib.h>
#include <algorithm>

using namespace Ember;

namespace
{
	struct Layout
	{
		float font = ImGui::GetFontSize();
		float inset = ImTrunc(font * .8f);
		float button = ImMax(ImGui::GetFrameHeight(), ImTrunc(font * 1.8f));
		float footer = ImTrunc(inset * .65f);
		float chrome = inset + footer * 2 + button;
	};

	bool SendButton(ImVec2 pos, float size, bool busy, bool ready)
	{
		ImGui::SetCursorScreenPos(pos);
		ImGui::BeginDisabled(!busy && !ready);
		const bool pressed = ImGui::InvisibleButton(busy ? "##stop" : "##send", {size, size}, ImGuiButtonFlags_EnableNav);
		const ImVec2 center = pos + ImVec2(size, size) * .5f;
		ImDrawList* draw = ImGui::GetWindowDrawList();
		ImGuiCol_ fill = ImGui::IsItemHovered() ? ImGuiCol_TextLink : ImGuiCol_Text;
		draw->AddCircleFilled(center, size * .5f, ImGui::GetColorU32(fill));
		const ImU32 ink = ImGui::GetColorU32(ImGuiCol_WindowBg);
		const float r = size * .2f;
		if (busy)
		{
			draw->AddRectFilled(center - ImVec2(r, r), center + ImVec2(r, r), ink, 2.f);
		}
		else
		{
			const ImVec2 tip = center - ImVec2(0, r);
			const float stroke = ImMax(1.5f, size * .06f);
			draw->AddLine(tip, center + ImVec2(0, r), ink, stroke);
			draw->AddLine(tip, center - ImVec2(r, 0), ink, stroke);
			draw->AddLine(tip, center + ImVec2(r, 0), ink, stroke);
		}
		ImGui::SetItemTooltip("%s", busy ? "Stop" : "Send (Enter)   New line (Shift+Enter)");
		ImGui::EndDisabled();
		return pressed;
	}
}

float EmberComposer::Height(const std::string& draft, float width, float maxHeight) const
{
	// Measure the visible prefix with the same wrapping rules as InputTextMultiline.
	const Layout ui;
	const float wrap = ImMax(1.f, width - 2 * ui.inset - ImGui::GetStyle().ScrollbarSize);
	const char* p = draft.data();
	const char* end = p + draft.size();
	int lines = 1;
	while (p < end && lines < 8)
	{
		p = ImFontCalcWordWrapPositionEx(ImGui::GetFont(), ui.font, p, end, wrap, ImDrawTextFlags_WrapKeepBlanks);
		if (p == end)
			break;
		if (*p == '\n')
			++p;
		++lines;
	}
	return ImMax(ui.chrome + ui.font, ImMin(maxHeight, ui.chrome + ui.font * lines));
}

namespace
{
	void Label(const std::string& text, ImVec2 pos, float width, ImVec4 color)
	{
		if (width <= 0)
			return;
		ImGui::PushStyleColor(ImGuiCol_Text, color);
		ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(), pos, pos + ImVec2(width, ImGui::GetFontSize()), pos.x + width, text.data(),
			text.data() + text.size(), nullptr);
		ImGui::PopStyleColor();
	}

	void Label(const std::string& text, ImVec2 pos, float width, ImGuiCol color)
	{
		Label(text, pos, width, ImGui::GetStyleColorVec4(color));
	}

	bool ChoiceRow(const std::string& id, const std::string& text, bool selected, const std::string& badge = {}, const std::string& detail = {})
	{
		const float em = ImGui::GetFontSize();
		const float height = ImGui::GetFrameHeight();
		const float width = ImGui::GetContentRegionAvail().x;
		const ImVec2 pos = ImGui::GetCursorScreenPos() + ImVec2(.25f * em, (height - em) / 2);
		const bool pressed = ImGui::Selectable(id.c_str(), false, ImGuiSelectableFlags_NoAutoClosePopups, {0, height});
		ImDrawList* draw = ImGui::GetWindowDrawList();
		float limit = width - 2 * em;
		if (selected)
		{
			ImGui::RenderCheckMark(draw, pos + ImVec2(limit + .25f * em, .1f * em), ImGui::GetColorU32(ImGuiCol_Text), .85f * em);
		}
		const float detailWidth = ImGui::CalcTextSize(detail.c_str()).x;
		if (!detail.empty() && limit - detailWidth > 6 * em)
		{
			limit -= detailWidth;
			draw->AddText(pos + ImVec2(limit, 0), ImGui::GetColorU32(ImGuiCol_TextDisabled), detail.c_str());
			limit -= .5f * em;
		}
		Label(text, pos, limit, ImGuiCol_Text);
		if (!badge.empty())
		{
			const float x = ImGui::CalcTextSize(text.c_str()).x + .75f * em;
			ImGui::PushFont(nullptr, em * .82f);
			const float w = ImGui::CalcTextSize(badge.c_str()).x;
			if (x + w + .3f * em < limit)
			{
				draw->AddRectFilled(pos + ImVec2(x - .25f * em, 0), pos + ImVec2(x + w + .25f * em, em),
					ImGui::GetColorU32(ImGuiCol_TextLink, .16f), .22f * em);
				draw->AddText(pos + ImVec2(x, .08f * em), ImGui::GetColorU32(ImGuiCol_TextLink), badge.c_str());
			}
			ImGui::PopFont();
		}
		return pressed;
	}
}

bool EmberComposer::ModelList(const ModuleAI& ai, Profile& choice)
{
	bool any = false;
	bool clicked = false;
	const auto matches = [&](const std::string& value)
	{
		return filter.empty() || ImStristr(value.c_str(), nullptr, filter.c_str(), nullptr);
	};
	for (const Ember::Profile& profile : ai.Profiles())
	{
		const std::string provider = ProviderName(profile.provider);
		const bool entireGroup = matches(profile.name) || matches(provider);
		const std::shared_ptr<const Ember::PriceList> prices = ai.Prices(profile.provider);
		bool heading = false;
		auto row = [&](const std::string& id, const ModelInfo& info)
		{
			if (!entireGroup && !matches(id) && !matches(info.name))
				return;
			if (!heading)
			{
				if (any)
				{
					ImGui::Separator();
				}
				heading = any = true;
				const std::string name = ImStricmp(provider.c_str(), profile.name.c_str()) == 0
					? provider + (Local(profile.provider) ? "" : " Account")
					: profile.name;
				const std::map<std::string, EmberComposer::Discovery>::iterator refresh = discoveries.find(profile.id);
				const bool pending = refresh != discoveries.end() && refresh->second.job;
				const std::string shown = pending ? name + "   Refreshing..." : name;
				const float room = ImGui::GetContentRegionAvail().x;
				const ImVec2 pos = ImGui::GetCursorScreenPos();
				ImGui::Dummy({ImMax(1.f, room), ImGui::GetTextLineHeight()});
				Label(shown, pos, room, ImGuiCol_TextDisabled);
				if (!pending && refresh != discoveries.end() && !refresh->second.error.empty())
				{
					const float offset = ImGui::CalcTextSize(shown.c_str()).x;
					if (offset < room)
					{
						Label(" (" + refresh->second.error + ")", pos + ImVec2(offset, 0), room - offset, EditorTheme::Error);
					}
				}
				ImGui::SetItemTooltip("%s / %s", provider.c_str(), profile.name.c_str());
			}
			const std::string& name = info.name.empty() ? id : info.name;
			bool selected = choice.id == profile.id && choice.model == id;
			const ModelPrice* price = nullptr;
			if (prices && prices->contains(id))
				price = &prices->at(id);
			std::string rates;
			if (profile.provider == Provider::ChatGPT)
				rates = "ChatGPT plan";
			else if (profile.provider == Provider::ClaudeCode)
				rates = "Claude Code";
			else if (price)
				rates = FormatRate(price->base.input) + "/" + FormatRate(price->base.output);
			else if (!id.empty() && !Local(profile.provider))
				rates = "Unpriced";
			if (ChoiceRow("##model/" + profile.id + "/" + id, id.empty() ? "No model selected" : name, selected, info.revision, rates))
			{
				choice = profile;
				choice.model = id;
				choice.RestoreEffort();
				clicked = true;
			}
			if (ImGui::IsItemHovered() && !id.empty())
			{
				ImGui::SetTooltip("%s%s", info.Description(id).c_str(), price ? PriceDetails(*price).c_str() : "");
			}
		};
		if ((!profile.models || profile.models->empty()) || (!profile.model.empty() && !profile.models->contains(profile.model)))
		{
			row(profile.model, profile.GetModelInfo());
		}
		for (const std::pair<const std::string, Ember::ModelInfo>* entry : profile.ListedModels())
			row(entry->first, entry->second);
	}
	if (!any)
		ImGui::TextDisabled("No matching models");
	return clicked;
}

bool EmberComposer::Picker(ModuleAI& ai, float width)
{
	for (std::pair<const std::string, EmberComposer::Discovery>& idEntry : discoveries)
	{
		EmberComposer::Discovery& refresh = idEntry.second;
		if (!refresh.job || !refresh.job->Done())
			continue;
		const Ember::Result& result = refresh.job->GetResult();
		refresh.error = result.error;
		ai.RememberModels(refresh.source, refresh.error.empty() ? std::make_shared<Models>(result.models) : nullptr);
		refresh.job.reset();
	}

	const Ember::Profile* active = ai.Active();
	const float em = ImGui::GetFontSize();
	const float height = ImGui::GetFrameHeight();
	const ImVec2 anchor = ImGui::GetCursorScreenPos();
	ImGui::BeginDisabled(ai.Profiles().empty());
	if (ImGui::InvisibleButton("##picker", {width, height}, ImGuiButtonFlags_EnableNav))
	{
		filter.clear();
		error.clear();
		std::erase_if(discoveries, [](const std::pair<const std::string, EmberComposer::Discovery>& entry)
		{
			return !entry.second.job;
		});
		if (ai.IsEnabled())
		{
			for (const Ember::Profile& profile : ai.Profiles())
			{
				if (!Local(profile.provider) && !UsesPlan(profile.provider) && !profile.hasKey)
					continue;
				EmberComposer::Discovery& refresh = discoveries[profile.id];
				if (refresh.job && SameConnection(refresh.source, profile))
				{
					continue; // Reopening while a refresh is pending reuses the same request.
				}
				if (refresh.job)
					refresh.job->Cancel();
				refresh = {profile, ai.Discover(profile), {}};
				refresh.source.models.reset();
			}
		}
		ImGui::OpenPopup("##models");
	}
	ImDrawList* draw = ImGui::GetWindowDrawList();
	if (ImGui::IsItemHovered() || ImGui::IsPopupOpen("##models"))
	{
		draw->AddRectFilled(anchor, anchor + ImVec2(width, height), ImGui::GetColorU32(ImGuiCol_ButtonHovered), em * .4f);
	}
	const ImVec2 pos = anchor + ImVec2(.3f * em, (height - em) * .5f);
	const float room = width - 1.65f * em;
	Label(!active ? "Select profile" : active->model.empty() ? active->name : active->ModelName(), pos, room, ImGuiCol_Text);
	ImGui::RenderArrow(draw, anchor + ImVec2(width - em, (height - .7f * em) / 2), ImGui::GetColorU32(ImGuiCol_TextDisabled), ImGuiDir_Up, .7f);
	if (active && ImGui::IsItemHovered())
	{
		ImGui::SetTooltip(
			"%s / %s\n%s", ProviderName(active->provider), active->name.c_str(), active->GetModelInfo().Description(active->model).c_str());
	}
	ImGui::EndDisabled();
	if (!ImGui::IsPopupOpen("##models"))
		return false;

	const ImGuiViewport* viewport = ImGui::GetWindowViewport();
	const float popupWidth = ImMin(em * 21, viewport->WorkSize.x - em);
	const float x = ImClamp(
		anchor.x + width - popupWidth, viewport->WorkPos.x + .5f * em, viewport->WorkPos.x + viewport->WorkSize.x - popupWidth - .5f * em);
	const float bottom = anchor.y - .35f * em;
	const float available = ImMax(4.f * em, bottom - viewport->WorkPos.y - .5f * em);
	ImGui::SetNextWindowPos({x, bottom}, ImGuiCond_Always, {0, 1});
	ImGui::SetNextWindowSizeConstraints({popupWidth, 0}, {popupWidth, available});
	ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, em * .65f);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ImTrunc(.75f * em), ImTrunc(.65f * em)));
	bool apply = false;
	if (ImGui::BeginPopup("##models", ImGuiWindowFlags_NoMove))
	{
		ImGui::SetNextItemWidth(-1);
		ImGui::InputTextWithHint("##filter", "Search models", &filter, ImGuiInputTextFlags_EscapeClearsAll);
		const float row = ImGui::GetFrameHeightWithSpacing();
		ImGui::SetNextWindowSizeConstraints({0, 0}, {FLT_MAX, ImClamp(available * .42f, row * 2, row * 8)});
		Ember::Profile choice = active ? *active : Profile{};
		if (ImGui::BeginChild("Accounts", {0, 0}, ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysAutoResize))
		{
			apply = ModelList(ai, choice);
		}
		ImGui::EndChild();
		if (apply)
		{
			if (!SupportsTemperature(choice))
				choice.temperature = -1;
			error = ai.Save(choice, {}, false, true);
			if (error.empty())
				ImGui::CloseCurrentPopup();
		}
		if (!error.empty())
			ImGui::TextWrapped("%s", error.c_str());
		ImGui::EndPopup();
	}
	ImGui::PopStyleVar(2);
	return apply;
}

bool EmberComposer::EffortPicker(ModuleAI& ai, float width)
{
	const Ember::Profile* profile = ai.Active();
	const std::vector<std::string> options = profile ? ReasoningOptions(*profile) : std::vector<std::string>{};
	const bool enabled = !options.empty();
	const std::string label = EffortPreview(profile);
	const float em = ImGui::GetFontSize();
	const float height = ImGui::GetFrameHeight();
	const ImVec2 anchor = ImGui::GetCursorScreenPos();
	ImGui::BeginDisabled(!enabled);
	if (ImGui::InvisibleButton("##effortPicker", {width, height}, ImGuiButtonFlags_EnableNav))
	{
		error.clear();
		ImGui::OpenPopup("##efforts");
	}
	ImDrawList* draw = ImGui::GetWindowDrawList();
	if (ImGui::IsItemHovered() || ImGui::IsPopupOpen("##efforts"))
	{
		draw->AddRectFilled(anchor, anchor + ImVec2(width, height), ImGui::GetColorU32(ImGuiCol_ButtonHovered), em * .4f);
	}
	const ImGuiCol_ color = enabled ? ImGuiCol_TextLink : ImGuiCol_TextDisabled;
	const ImVec2 pos = anchor + ImVec2(.25f * em, (height - em) * .5f);
	const ImU32 ink = ImGui::GetColorU32(color);
	if (width >= 1.25f * em)
	{
		draw->AddTriangleFilled(pos + ImVec2(.53f, .04f) * em, pos + ImVec2(0, .56f) * em, pos + ImVec2(.4f, .56f) * em, ink);
		draw->AddTriangleFilled(pos + ImVec2(.22f, .96f) * em, pos + ImVec2(.74f, .4f) * em, pos + ImVec2(.33f, .4f) * em, ink);
	}
	Label(label, pos + ImVec2(em, 0), width - 2.5f * em, color);
	if (width > 2.3f * em)
		ImGui::RenderArrow(draw, anchor + ImVec2(width - em, (height - .7f * em) / 2), ink, ImGuiDir_Up, .7f);
	ImGui::EndDisabled();
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
	{
		if (enabled)
			ImGui::SetTooltip("Reasoning effort: %s", label.c_str());
		else if (label == "Unknown")
			ImGui::SetTooltip("Could not verify effort levels. Open the model picker to refresh.");
		else
			ImGui::SetTooltip("This API and model have no available effort controls.");
	}
	if (!enabled || !ImGui::IsPopupOpen("##efforts"))
		return false;
	const ImGuiViewport* viewport = ImGui::GetWindowViewport();
	const float popupWidth = ImMin(16 * em, viewport->WorkSize.x - em);
	const float x = ImMax(viewport->WorkPos.x + .5f * em, anchor.x + width - popupWidth);
	const float bottom = anchor.y - .35f * em;
	ImGui::SetNextWindowPos({x, bottom}, ImGuiCond_Always, {0, 1});
	ImGui::SetNextWindowSizeConstraints({popupWidth, 0}, {popupWidth, ImMax(4 * em, bottom - viewport->WorkPos.y - .5f * em)});
	ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, em * .65f);
	bool changed = false;
	if (ImGui::BeginPopup("##efforts", ImGuiWindowFlags_NoMove))
	{
		Ember::Profile choice = *profile;
		auto select = [&](const std::string& value)
		{
			std::string text = EffortLabel(value);
			if (value == "default" && !choice.GetModelInfo().defaultEffort.empty())
			{
				text += " (" + EffortLabel(choice.GetModelInfo().defaultEffort) + ")";
			}
			if (ChoiceRow("##effort/" + value, text, choice.reasoning == value))
			{
				choice.SetEffort(value);
				changed = true;
			}
		};
		select("");
		select("default");
		ImGui::Separator();
		for (const std::string& option : options)
			select(option);
		if (changed)
		{
			error = ai.Save(choice, {}, false, true);
			if (error.empty())
				ImGui::CloseCurrentPopup();
		}
		if (!error.empty())
			ImGui::TextWrapped("%s", error.c_str());
		ImGui::EndPopup();
	}
	ImGui::PopStyleVar();
	return changed;
}

const Worker* EmberComposer::Recipient(const std::string& draft, const Team* team)
{
	if (!team)
		return nullptr;
	const size_t first = draft.find_first_not_of(" \t\r\n");
	if (first == draft.npos || draft[first] != '@')
		return nullptr;
	const size_t end = draft.find_first_of(" \t\r\n,:", first);
	const std::string name = LowerCase(draft.substr(first + 1, end - first - 1));
	for (const std::unique_ptr<Ember::Worker>& member : team->workers)
	{
		if (LowerCase(member->name) == name)
			return member.get();
	}
	return nullptr;
}

std::string EmberComposer::MessageBody(const std::string& draft)
{
	const size_t first = draft.find_first_not_of(" \t\r\n");
	if (first == draft.npos || draft[first] != '@')
		return draft;
	const size_t end = draft.find_first_of(" \t\r\n,:", first);
	if (end == draft.npos)
		return {};
	const size_t body = draft.find_first_not_of(" \t\r\n,:", end);
	return body == draft.npos ? std::string{} : draft.substr(body);
}

EmberComposer::Action EmberComposer::Draw(ModuleAI& ai, Conversation& chat, float height, bool canSend, bool focus, ChatSession* chatSession)
{
	std::string& draft = chat.draft;
	const bool busy = chat.Busy();
	const Layout ui;
	const ImVec2 pos = ImGui::GetCursorScreenPos();
	const float width = ImMax(1.f, ImGui::GetContentRegionAvail().x);
	const ImVec2 end = pos + ImVec2(width, height);
	ImDrawList* draw = ImGui::GetWindowDrawList();
	draw->AddRectFilled(pos, end, ImGui::GetColorU32(ImGuiCol_Button), ui.font * 1.1f);
	ImGui::BeginGroup();
	ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(0, 0, 0, 0));
	ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.f);
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0, 0));
	const ImVec2 top = pos + ImVec2(ui.inset, ui.inset);
	ImGui::SetCursorScreenPos(top);
	if (std::exchange(chat.addSkill, false))
	{
		if (!draft.empty() && !std::isspace((unsigned char)draft.back()))
			draft += " ";
		draft += "$";
		focus = true;
	}
	if (focus)
	{
		// A quotation can be inserted while the composer already owns keyboard focus.
		if (ImGuiInputTextState* input = ImGui::GetInputTextState(ImGui::GetID("##draft")))
		{
			input->ReloadUserBufAndMoveToEnd();
		}
		ImGui::SetKeyboardFocusHere();
	}
	const bool enter =
		mentions.Draw("##draft", draft, {ImMax(1.f, width - 2 * ui.inset), ImMax(ui.font, height - ui.chrome)}, ai.skills, &chat, chatSession);
	const Ember::Team* team = chatSession ? chatSession->ActiveTeam() : nullptr;
	const Ember::Worker* recipient = Recipient(draft, team);
	// Keep the address in the draft so SendDraft can reject a stale destination.
	if (recipient && (team->closed || recipient->status == "Closed"))
		recipient = nullptr;
	const bool ready =
		recipient ? !MessageBody(draft).empty() : canSend && (!chat.attached.empty() || draft.find_first_not_of(" \t\r\n") != draft.npos);
	if (enter && (busy || !ready))
		ImGui::SetKeyboardFocusHere(-1);
	if (draft.empty())
	{
		draw->PushClipRect(pos, end, true);
		draw->AddText(top + ImVec2(2, 0), ImGui::GetColorU32(ImGuiCol_TextDisabled), "Ask Ember anything...");
		draw->PopClipRect();
	}
	if (ImGui::IsItemActive())
	{
		draw->AddRect(pos, end, ImGui::GetColorU32(ImGuiCol_TextLink, .55f), ui.font * 1.1f);
		// The outline already marks the message box, so ImGui does not have to draw its own.
		ImGui::SetNavCursorVisible(false);
	}
	ImGui::PopStyleVar();

	const Ember::Profile* active = ai.Active();
	ImGui::PopStyleVar();
	ImGui::PopStyleColor();
	const ImVec2 button = end - ImVec2(ui.footer + ui.button, ui.footer + ui.button);
	const float y = button.y + (ui.button - ImGui::GetFrameHeight()) * .5f;
	const bool steering = busy && (recipient || ((chat.task || (chatSession && !chatSession->workingScene.empty())) && !chat.image));
	const float sendWidth = steering && ready ? ui.button + ui.footer : 0;
	float left = top.x;
	if (!recipient && attachButton && chatSession && chatSession->vault.Enabled())
	{
		ImGui::SetCursorScreenPos({pos.x + ui.footer, button.y});
		attachButton(ui.button);
		left = pos.x + ui.footer * 2 + ui.button;
	}
	const float room = ImMax(0.f, button.x - left - ui.footer - sendWidth);
	const char* model = !active ? "Select profile" : active->model.empty() ? active->name.c_str() : active->ModelName().c_str();
	const std::string level = EffortPreview(active);
	const float reserve = room >= 9 * ui.font ? 3.8f * ui.font : 0;
	const float space = room - reserve;
	const float fullWidth = ImGui::CalcTextSize(level.c_str()).x + 2.8f * ui.font;
	const float effortWidth = space >= fullWidth + 5 * ui.font ? fullWidth : ImMin(space * .4f, 1.65f * ui.font);
	const float pickerWidth = ImMin(space - effortWidth, ImMin(ui.font * 26, ImGui::CalcTextSize(model).x + 1.8f * ui.font));
	bool applying = false;
	if (recipient)
	{
		std::string target = "To " + recipient->name;
		if (!recipient->model.empty())
			target += "   " + recipient->model;
		Label(target, {left, button.y + (ui.button - ui.font) * .5f}, room, ImGuiCol_TextLink);
	}
	else
	{
		context.Draw(ai, chat, {left, button.y + (ui.button - ui.font * .88f) / 2}, room - pickerWidth - effortWidth - ui.footer);
	}
	if (!recipient && pickerWidth > 0)
	{
		const float right = button.x - sendWidth - ui.footer;
		ImGui::PushOverrideID(ImGui::GetCurrentWindow()->ID);
		ImGui::SetCursorScreenPos({right - effortWidth - pickerWidth, y});
		applying = Picker(ai, pickerWidth);
		ImGui::SetCursorScreenPos({right - effortWidth, y});
		if (EffortPicker(ai, effortWidth))
			applying = true;
		ImGui::PopID();
	}
	const bool pressed = SendButton(button, ui.button, busy, ready);
	const bool steer = sendWidth > 0 && SendButton(button - ImVec2(sendWidth, 0), ui.button, false, true);
	ImGui::SetCursorScreenPos(pos);
	ImGui::Dummy({width, height});
	ImGui::EndGroup();
	if (applying)
		return Action::None;
	if (steering && ready && (enter || steer))
		return Action::Send;
	if (busy)
		return pressed ? Action::Stop : Action::None;
	return (enter || pressed) && ready ? Action::Send : Action::None;
}

bool EmberComposer::Writing() const
{
	return mentions.Active();
}

bool EmberComposer::Suggesting() const
{
	return mentions.Suggesting();
}
