#define IMGUI_DEFINE_MATH_OPERATORS
#include "EmberSkillUI.h"
#include "EmberProtocol.h"
#include "ModuleAI.h"
#include "Docs.h"
#include "ModuleFileSystem.h"
#include <ImGui/imgui_internal.h>
#include <misc/cpp/imgui_stdlib.h>
#include <SDL3/SDL.h>
#include <algorithm>
#include <utility>

namespace Ember
{
	namespace
	{
		void SDLCALL FolderChosen(void* data, const char* const* list, int)
		{
			std::unique_ptr<std::promise<std::string>> result(static_cast<std::promise<std::string>*>(data));
			result->set_value(list && *list ? *list : "");
		}

		void Inspect(const Skill& item)
		{
			ImGui::TextWrapped("%s", item.description.c_str());
			if (item.scripts)
				ImGui::TextWrapped("This package includes scripts. Ember cannot run them.");
			for (const std::pair<const std::string, std::string>& fileEntry : item.files)
			{
				const std::string& file = fileEntry.first;
				const std::string& content = fileEntry.second;
				if (ImGui::TreeNode(file.c_str(), "%s   %s", file.c_str(), SizeLabel(content.size()).c_str()))
				{
					if (content.contains('\0'))
						ImGui::TextDisabled("Binary file");
					else
					{
						ImGui::PushTextWrapPos(0);
						ImGui::TextUnformatted(content.data(), content.data() + (std::min)(content.size(), size_t(65536)));
						ImGui::PopTextWrapPos();
					}
					ImGui::TreePop();
				}
			}
		}

		void Reload(ImGuiID id, int cursor)
		{
			if (ImGuiInputTextState* state = ImGui::GetInputTextState(id))
			{
				state->ReloadUserBufAndKeepSelection();
				state->ReloadSelectionStart = state->ReloadSelectionEnd = cursor;
			}
		}
	}

	namespace
	{
		std::string ProfileLabel(const Profile& profile)
		{
			std::string billing = "API key";
			if (UsesPlan(profile.provider))
				billing = "Subscription";
			else if (Local(profile.provider))
				billing = "Local";
			else if (profile.provider == Provider::OpenCode)
				billing = "Go or credits";
			return profile.name + "  /  " + ProviderName(profile.provider) + "  /  " + profile.model + "  /  " + billing;
		}

		bool DrawWorkerRole(const ModuleAI& ai, const char* name, WorkerRoleSettings& role)
		{
			ImGui::PushID(name);
			ImGui::Spacing();
			bool changed = ImGui::Checkbox(name, &role.enabled);
			const Profile* chosen = ai.Active();
			std::string label = "Inherit Ember";
			if (!role.profile.empty())
			{
				const std::vector<Ember::Profile>& profiles = ai.Profiles();
				const std::vector<Ember::Profile>::const_iterator saved = std::ranges::find(profiles, role.profile, &Profile::id);
				chosen = saved == profiles.end() ? nullptr : &*saved;
				if (chosen && role.Matches(*chosen))
					label = ProfileLabel(*chosen);
				else
				{
					label = "Unavailable or changed. Select a profile.";
					chosen = nullptr;
				}
			}
			ImGui::BeginDisabled(!role.enabled);
			ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 5);
			if (ImGui::BeginCombo("Profile", label.c_str()))
			{
				if (ImGui::Selectable("Inherit Ember", role.profile.empty()))
				{
					role.Select(nullptr);
					chosen = ai.Active();
					changed = true;
				}
				for (const Ember::Profile& profile : ai.Profiles())
				{
					ImGui::PushID(profile.id.c_str());
					if (ImGui::Selectable(ProfileLabel(profile).c_str(), !role.profile.empty() && chosen == &profile))
					{
						role.Select(&profile);
						chosen = &profile;
						changed = true;
					}
					ImGui::PopID();
				}
				ImGui::EndCombo();
			}
			if (chosen)
				ImGui::SetItemTooltip("%s", ProfileLabel(*chosen).c_str());
			if (role.profile.empty() && chosen)
				ImGui::TextDisabled("%s", ProfileLabel(*chosen).c_str());
			const std::vector<std::string> levels = chosen ? ReasoningOptions(*chosen) : std::vector<std::string>{};
			ImGui::BeginDisabled(levels.empty() && role.effort.empty());
			ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 5);
			if (ImGui::BeginCombo("Effort", EffortLabel(role.effort).c_str()))
			{
				auto option = [&](const std::string& value)
				{
					if (ImGui::Selectable(EffortLabel(value).c_str(), role.effort == value))
					{
						role.effort = value;
						changed = true;
					}
				};
				option("");
				option("default");
				for (const std::string& level : levels)
					option(level);
				ImGui::EndCombo();
			}
			ImGui::EndDisabled();
			ImGui::EndDisabled();
			ImGui::PopID();
			return changed;
		}
	}

	void SkillSettings::DrawSubagents(ModuleAI& ai)
	{
		Ember::Skills& skills = ai.skills;
		ImGui::TextWrapped(
			"Ember can work alongside the team. Workers share the task's permissions and request limit. Evolve shares the worker limit and uses its practice model.");
		ImGui::SetNextItemWidth(180);
		bool changed = ImGui::SliderInt("Maximum simultaneous sub-agents", &skills.concurrency, 0, 16, "%d", ImGuiSliderFlags_AlwaysClamp);
		ImGui::SetItemTooltip("0 disables delegation. The limit excludes Ember.");
		if (skills.textOnly)
			ImGui::TextWrapped("Turn off Text only under Skills to use sub-agents.");
		if (ImGui::Checkbox("Allow automatic delegation", &skills.automaticDelegation))
			changed = true;
		ImGui::SetItemTooltip("When off, only delegate when you explicitly ask.");
		ImGui::SeparatorText("Profiles");
		ImGui::TextWrapped(
			"Selected profiles can send project content to another provider and use its subscription or API credits. An unavailable profile blocks that worker.");
		if (DrawWorkerRole(ai, "Allow developer agents", skills.developer))
			changed = true;
		if (DrawWorkerRole(ai, "Allow animator agents", skills.animator))
			changed = true;
		if (DrawWorkerRole(ai, "Allow research agents", skills.researcher))
			changed = true;
		if (DrawWorkerRole(ai, "Allow reviewer agents", skills.reviewer))
			changed = true;
		ImGui::SeparatorText("Appearance");
		if (ImGui::Checkbox("Show mini Embers", &skills.showMiniEmbers))
			changed = true;
		if (ImGui::Checkbox("Task-specific animations", &skills.taskAnimations))
			changed = true;
		if (changed)
		{
			try
			{
				skills.Save();
				notice.clear();
			}
			catch (const std::exception& e)
			{
				notice = e.what();
			}
		}
		if (!notice.empty())
			ImGui::TextWrapped("%s", notice.c_str());
		if (!skills.error.empty())
			ImGui::TextWrapped("%s", skills.error.c_str());
	}

	void SkillSettings::Draw(Skills& skills)
	{
		auto attempt = [&]<class Fn>(Fn fn)
		{
			try
			{
				notice.clear();
				fn();
			}
			catch (const std::exception& e)
			{
				notice = e.what();
			}
		};
		if (ImGui::Button("Import folder...") && !chosen.valid())
		{
			std::promise<std::string>* result = new std::promise<std::string>;
			chosen = result->get_future();
			SDL_ShowOpenFolderDialog(FolderChosen, result, nullptr, nullptr, false);
		}
		ImGui::SameLine();
		if (ImGui::Button("Refresh"))
			skills.Refresh(true);
		ImGui::TextWrapped(
			"Skills are shared across your projects. In Manual mode a skill runs only when you mention it with $ or @. In Automatic mode the model can also load it when useful.");
		if (ImGui::Checkbox("Text only (no tool calling)", &skills.textOnly))
			attempt([&]
			{
				skills.Save();
			});
		if (skills.textOnly)
			ImGui::TextWrapped(
				"Manual skills and AGENTS.md remain available. Automatic selection, subagents and editor actions require tools.");
		if (chosen.valid() && chosen.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
		{
			std::string path = chosen.get();
			if (!path.empty())
			{
				attempt([&]
				{
					pending.reset();
					pending = InspectSkill(Native(path));
				});
			}
		}
		if (!notice.empty())
			ImGui::TextWrapped("%s", notice.c_str());
		if (!skills.error.empty())
			ImGui::TextWrapped("%s", skills.error.c_str());
		if (pending)
		{
			ImGui::SeparatorText("Review import");
			ImGui::TextWrapped("$%s   %s", pending->name.c_str(), pending->title.c_str());
			Inspect(*pending);
			bool duplicate = skills.entries.contains(pending->name);
			ImGui::TextWrapped("Only trust instructions and resources you are willing to share with the selected provider.");
			if (duplicate)
				ImGui::TextWrapped("A skill with this name exists. Replacing it keeps the engine original available for restore.");
			if (ImGui::Button(duplicate ? "Trust and replace" : "Trust and import"))
			{
				attempt([&]
				{
					skills.Install(*pending, duplicate);
					pending.reset();
				});
			}
			ImGui::SameLine();
			if (ImGui::Button("Cancel import"))
				pending.reset();
		}
		ImGui::Separator();
		ImGui::InputTextWithHint("##findSkill", "Search skills", &search);
		std::string term = LowerCase(search);
		for (std::pair<const std::string, Ember::Skill>& nameEntry : skills.entries)
		{
			const std::string& name = nameEntry.first;
			Ember::Skill& item = nameEntry.second;
			if (!LowerCase(name + " " + item.title + " " + item.description).contains(term))
				continue;
			ImGui::PushID(name.c_str());
			ImGui::Separator();
			if (ImGui::Checkbox("##enabled", &item.enabled))
				attempt([&]
				{
					skills.Save();
				});
			ImGui::SetItemTooltip("Enable $%s", name.c_str());
			ImGui::SameLine();
			ImGui::TextWrapped("%s   $%s", item.title.c_str(), name.c_str());
			ImGui::TextDisabled("%s", item.bundled ? "Engine default" : "User skill");
			ImGui::SetItemTooltip("%s", Utf8(skills.Folder(item)).c_str());
			ImGui::SameLine();
			int mode = item.automatic;
			ImGui::SetNextItemWidth(130);
			if (ImGui::Combo("##activation", &mode, "Manual\0Automatic\0"))
			{
				item.automatic = mode == 1;
				attempt([&]
				{
					skills.Save();
				});
			}
			ImGui::SetItemTooltip(
				"Manual: runs only when mentioned with $ or @. Automatic: the model can load it when useful, even without a mention.");
			ImGui::TextWrapped("%s", item.description.c_str());
			if (!item.trusted)
				ImGui::TextWrapped("The files changed. Review them before using this version.");
			if (ImGui::TreeNode("View instructions and files"))
			{
				Inspect(item);
				if (!item.trusted && ImGui::Button("Trust this version"))
				{
					attempt([&]
					{
						skills.Trust(item);
						item.trusted = true;
					});
				}
				ImGui::TreePop();
			}
			bool remove = false;
			if (!item.bundled)
			{
				const char* action = skills.defaults.contains(name) ? "Restore engine default" : "Remove";
				if (removing == name)
				{
					if (ImGui::Button("Confirm removal"))
						remove = true;
					ImGui::SameLine();
					if (ImGui::Button("Cancel"))
						removing.clear();
				}
				else if (ImGui::Button(action))
					removing = name;
			}
			ImGui::PopID();
			if (remove)
			{
				attempt([&]
				{
					skills.Remove(name);
				});
				removing.clear();
				break;
			}
		}
	}

	void MentionInput::Search(Skills& skills, ChatSession* chatSession)
	{
		candidates.clear();
		std::string term = LowerCase(query.substr(1));
		auto matches = [&](const std::string& value)
		{
			return LowerCase(value).contains(term);
		};
		if (chatSession && query.front() == '@' && chatSession->Current().draft.find_first_not_of(" \t\r\n") == start)
		{
			Ember::Team* team = chatSession->ActiveTeam();
			if (team && !team->closed)
			{
				for (const std::unique_ptr<Ember::Worker>& member : team->workers)
				{
					if (member->image || member->status == "Closed" || member->status == "Cancelled")
						continue;
					if (!matches(member->name + " " + member->specialty + " " + member->role))
						continue;
					candidates.push_back({"Team", member->name, member->name, member->specialty + "\n" + member->assignment});
				}
			}
		}
		for (std::pair<const std::string, Ember::Skill>& nameEntry : skills.entries)
		{
			const std::string& name = nameEntry.first;
			Ember::Skill& item = nameEntry.second;
			if (item.Available() && matches(name + " " + item.title + " " + item.description))
			{
				candidates.push_back({"Skills", name, name, item.description});
			}
		}
		if (!chatSession || query.front() != '@')
			return;
		if (chatSession->editor.execute)
		{
			try
			{
				if (chatSession->vault.identify)
				{
					std::map<std::string, std::string> paths;
					for (nlohmann::json& asset : chatSession->editor.execute({"assets", Json::object(), Access::Library}))
					{
						std::string path = asset.value("path", "");
						const FileSystemProperties& fs = *FileSystemProperties::Instance();
						if (!fs.IsAssetPath(path) || !fs.CanAIRead(path) || !matches(path))
						{
							continue;
						}
						std::string id = asset.value("id", "");
						if (id.empty() || paths.contains(path))
							id = chatSession->vault.identify(path);
						if (!id.empty())
							paths[path] = id;
					}
					for (std::pair<const std::string, std::string>& pathEntry : paths)
					{
						const std::string& path = pathEntry.first;
						std::string& id = pathEntry.second;
						candidates.push_back({"Files", path, id, path});
					}
				}
				for (nlohmann::json& node : chatSession->editor.execute({"hierarchy", Json::object(), Access::Hierarchy}))
				{
					std::string name = node.value("name", "");
					if (matches(name))
						candidates.push_back({"Scene Nodes", name, node.at("id"), node.at("id")});
				}
			}
			catch (const std::exception&)
			{
			}
		}
		if (chatSession->manual)
		{
			for (const std::pair<const std::string, Docs::Page>& idEntry : chatSession->manual->pages)
			{
				const std::string& id = idEntry.first;
				const Docs::Page& page = idEntry.second;
				if (matches(page.title + " " + id))
					candidates.push_back({"Docs", page.title, id, id});
			}
		}
	}

	bool MentionInput::Draw(const char* label, std::string& value, ImVec2 size, Skills& skills, Conversation* chat, ChatSession* chatSession)
	{
		ImGuiID id = ImGui::GetID(label);
		if (owner != id)
		{
			owner = id;
			query.clear();
			closed.clear();
			candidates.clear();
		}
		if (!candidates.empty() && (end > value.size() || value.compare(start, end - start, query) != 0))
		{
			candidates.clear();
			query.clear();
		}
		const Ember::Team* team = chatSession ? chatSession->ActiveTeam() : nullptr;
		if (team && team->closed)
			team = nullptr;
		if (!candidates.empty() && candidates.front().group == "Team")
		{
			const size_t removed = std::erase_if(candidates, [&](const Item& item)
			{
				if (item.group != "Team")
					return false;
				const Ember::Worker* worker = team ? team->Find(item.id) : nullptr;
				return !worker || worker->status == "Closed" || worker->status == "Cancelled";
			});
			if (removed)
				selected = 0;
		}
		bool open = Suggesting();
		auto select = [&]
		{
			Ember::MentionInput::Item& item = candidates[selected];
			std::string token = query.front() + item.label;
			if (item.group != "Skills" && item.group != "Team" && chat)
			{
				std::pair<std::string, std::string> ref = std::pair{item.group, item.id};
				std::string prefix = "@[" + item.group + ": " + item.label;
				token = prefix + "]";
				for (int n = 2; chat->mentions.contains(token) && chat->mentions.at(token) != ref; ++n)
				{
					token = prefix + " #" + std::to_string(n) + "]";
				}
				chat->mentions[token] = ref;
			}
			value.replace(start, end - start, token + " ");
			Reload(id, int(start + token.size() + 1));
			candidates.clear();
			query.clear();
		};
		bool handled = false;
		if (open)
		{
			for (ImGuiKey key : {ImGuiKey_Enter, ImGuiKey_KeypadEnter, ImGuiKey_Tab, ImGuiKey_Escape, ImGuiKey_UpArrow, ImGuiKey_DownArrow})
			{
				if (!ImGui::IsKeyPressed(key, ImGuiInputFlags_Repeat, id))
					continue;
				ImGui::SetKeyOwner(key, ImGui::GetID("##completion"), ImGuiInputFlags_LockThisFrame);
				if (key == ImGuiKey_Escape)
				{
					closed = query;
					candidates.clear();
				}
				else if (key == ImGuiKey_UpArrow || key == ImGuiKey_DownArrow)
				{
					selected = (selected + int(candidates.size()) + (key == ImGuiKey_UpArrow ? -1 : 1)) % int(candidates.size());
				}
				else
					select();
				handled = true;
				break;
			}
		}
		ImVec2 top = ImGui::GetCursorScreenPos();
		ImVec2 padding = ImGui::GetStyle().FramePadding;
		ImGuiInputTextFlags_ flags = ImGuiInputTextFlags_WordWrap;
		bool enter = ImGui::InputTextMultiline(
			label, &value, size, flags | (chat ? ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CtrlEnterForNewLine : 0));
		bool active = ImGui::IsItemActive();
		ImGuiInputTextState* state = ImGui::GetInputTextState(id);
		size_t cursor = active && state ? (std::min)(size_t(state->GetCursorPos()), value.size()) : value.size();
		if (handled && !candidates.empty() && state)
		{
			state->SetSelection(int(end), int(end));
			cursor = end;
		}
		if (active && !handled)
		{
			end = cursor;
			start = end;
			while (start && (std::isalnum((unsigned char)value[start - 1]) || value[start - 1] == '-' || value[start - 1] == '_'))
			{
				--start;
			}
			std::string next;
			if (start && (value[start - 1] == '$' || (chat && value[start - 1] == '@')) &&
				(start == 1 || std::isspace((unsigned char)value[start - 2]) || value[start - 2] == '('))
			{
				--start;
				next = value.substr(start, end - start);
			}
			if (next != query)
			{
				if (next != closed)
					closed.clear();
				query = next;
				selected = 0;
				candidates.clear();
				if (!query.empty() && closed.empty())
					Search(skills, chatSession);
			}
		}
		if (chat && value.find_first_of("$@") != value.npos)
		{
			ImDrawList* draw = ImGui::GetWindowDrawList();
			draw->PushClipRect(top, top + size, true);
			const char* text = value.c_str();
			const char* finish = text + value.size();
			float font = ImGui::GetFontSize();
			float wrap = ImMax(1.f, size.x - 2 * padding.x - ImGui::GetStyle().ScrollbarSize);
			const char* line = text;
			ImVec2 at = top + padding - (active && state ? state->Scroll : ImVec2());
			while (line < finish && at.y < top.y + size.y)
			{
				const char* stop = ImFontCalcWordWrapPositionEx(ImGui::GetFont(), font, line, finish, wrap, ImDrawTextFlags_WrapKeepBlanks);
				for (const char* p = line; p < stop; ++p)
				{
					if (*p != '$' && *p != '@')
						continue;
					const char* q = p + 1;
					if (q < finish && *q == '[')
					{
						size_t close = value.find(']', q - text);
						if (close == value.npos)
							continue;
						q = text + close + 1;
						if (!chat->mentions.contains(std::string(p, q)))
							continue;
					}
					else
					{
						while (q < finish && (std::isalnum((unsigned char)*q) || *q == '-'))
						{
							++q;
						}
						const std::string word = std::string(p + 1, q);
						bool known = skills.entries.contains(word);
						if (!known && team && *p == '@' && size_t(p - text) == value.find_first_not_of(" \t\r\n"))
						{
							known = std::ranges::any_of(team->workers, [&](const std::unique_ptr<Ember::Worker>& worker)
							{
								return worker->status != "Closed" && LowerCase(worker->name) == LowerCase(word);
							});
						}
						if (!known)
							continue;
					}
					ImVec2 x = at + ImVec2(ImGui::CalcTextSize(line, p).x, 0);
					ImVec2 y = x + ImVec2(ImGui::CalcTextSize(p, (std::min)(q, stop)).x, font);
					draw->AddRectFilled(x, y, ImGui::GetColorU32(ImGuiCol_TextLink, .25f), 3);
					if (ImGui::IsMouseHoveringRect(x, y))
					{
						ImGui::SetTooltip("Right-click to remove %s", std::string(p, q).c_str());
						if (ImGui::IsMouseClicked(ImGuiMouseButton_Right))
						{
							int offset = int(p - text);
							value.erase(offset, q - p);
							Reload(id, offset);
							candidates.clear();
							query.clear();
							finish = stop = line;
							break;
						}
					}
				}
				if (stop == finish)
					break;
				line = stop + (*stop == '\n' || stop == line);
				at.y += font;
			}
			draw->PopClipRect();
		}
		if (!candidates.empty() && (active || open))
		{
			ImGuiViewport* viewport = ImGui::GetWindowViewport();
			float h = ImMin(ImGui::GetTextLineHeightWithSpacing() * ImMin(9, int(candidates.size()) + 1) + 16, viewport->WorkSize.y * .45f);
			float w = ImMin(ImMax(size.x, 280.f), ImMin(viewport->WorkSize.x, 540.f));
			float y = top.y - h;
			if (y < viewport->WorkPos.y)
				y = ImMin(top.y + size.y, viewport->WorkPos.y + viewport->WorkSize.y - h);
			ImGui::SetNextWindowPos({ImMin(top.x, viewport->WorkPos.x + viewport->WorkSize.x - w), y});
			ImGui::SetNextWindowSize({w, h});
			ImGui::SetNextWindowViewport(viewport->ID);
			int click = -1;
			if (ImGui::Begin(chat ? "##chatMentions" : "##projectMentions", nullptr,
					ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoDocking |
						ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav))
			{
				ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
				for (int i = 0; i < int(candidates.size()); ++i)
				{
					Ember::MentionInput::Item& item = candidates[i];
					ImGui::PushID(i);
					if (ImGui::Selectable((item.group + "    " + item.label).c_str(), i == selected, ImGuiSelectableFlags_SelectOnClick))
						click = i;
					ImGui::SetItemTooltip("%s", item.description.c_str());
					if (i == selected && (handled || !open))
						ImGui::SetScrollHereY();
					ImGui::PopID();
				}
			}
			ImGui::End();
			if (click >= 0)
			{
				selected = click;
				select();
				ImGui::ActivateItemByID(id);
			}
		}
		return enter && !handled;
	}

	void ProjectInstructions::Draw()
	{
		if (!skills)
			return;
		Ember::Skills& library = *skills;
		if (!library.projectError.empty())
			ImGui::TextWrapped("%s", library.projectError.c_str());
		ImGuiID id = ImGui::GetID("##agents");
		auto reset = [&]
		{
			original = text = library.agents;
			Reload(id, int(text.size()));
			notice.clear();
		};
		if (text == original && original != library.agents)
			reset();
		bool conflict = original != library.agents;
		ImGui::TextWrapped(
			"Saved instructions apply to every Ember chat in this project. Mention skills with $ and describe when to use them.");
		for (const std::string& name : SkillNames(text, false))
		{
			std::map<std::string, Ember::Skill>::iterator it = library.entries.find(name);
			if (it == library.entries.end() || !it->second.Available())
				ImGui::TextWrapped("Unavailable skill $%s", name.c_str());
		}
		if (conflict)
		{
			ImGui::TextWrapped("AGENTS.md changed on disk. Save is blocked to protect both edits.");
			if (ImGui::TreeNode("Compare saved version"))
			{
				ImGui::TextWrapped("%s", library.agents.c_str());
				ImGui::TreePop();
			}
			if (ImGui::Button("Discard draft and reload"))
				reset();
			if (ImGui::Button("Keep draft for merging"))
				original = library.agents;
		}
		if (!notice.empty())
			ImGui::TextWrapped("%s", notice.c_str());
		ImGui::SetNextItemWidth(110);
		ImGui::Combo("##view", &mode, "Source\0Split\0Preview\0");
		ImGui::SameLine();
		ImGui::BeginDisabled(conflict || text == original || !library.projectError.empty());
		bool save = ImGui::Button("Save");
		ImGui::EndDisabled();
		if (text != original)
		{
			ImGui::SameLine();
			ImGui::TextDisabled("Modified");
		}
		bool trust = false;
		if (!library.projectTrusted && !library.agents.empty() && text == original)
		{
			ImGui::TextWrapped("Review this project's instructions before sharing them with Ember.");
			trust = ImGui::Button("Trust saved instructions");
		}
		ImVec2 size = ImGui::GetContentRegionAvail();
		size.y = ImMax(160.f, size.y - 5);
		size.x = ImMax(1.f, mode == 1 ? (size.x - ImGui::GetStyle().ItemSpacing.x) * .5f : size.x);
		if (mode != 2)
		{
			input.Draw("##agents", text, size, library);
			if (ImGui::IsItemActive() && ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_S, false) && !conflict && text != original)
				save = true;
		}
		if (mode == 1)
			ImGui::SameLine();
		if (mode != 0)
		{
			if (ImGui::BeginChild("##preview", size, ImGuiChildFlags_Borders))
			{
				preview.Begin();
				preview.Message(0, false, text);
				preview.End(false);
			}
			ImGui::EndChild();
		}
		try
		{
			if (trust)
				library.TrustProject(original);
			if (save)
			{
				library.SaveProject(original, text);
				original = text;
				notice = "Saved AGENTS.md";
			}
		}
		catch (const std::exception& e)
		{
			notice = e.what();
		}
	}
}

namespace Ember
{
	bool MentionInput::Active() const
	{
		return owner && ImGui::GetActiveID() == owner;
	}

	bool MentionInput::Suggesting() const
	{
		return Active() && !candidates.empty();
	}
}
