#ifdef __APPLE__
#include "Platform/macOS/Desktop.h"
#endif
#define IMGUI_DEFINE_MATH_OPERATORS
#include "EmberBrowser.h"
#include "EmberAnimation.h"
#include "EmberWeb.h"
#include "ImGuiColorTextEdit/TextEditor.h"
#include "EmberSettings.h"
#include "GameConfig.h"
#include "Graphics.h"
#include "ModuleFileSystem.h"
#include <ImGui/imgui_internal.h>
#include <misc/cpp/imgui_stdlib.h>
#include <SDL3/SDL.h>
#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#endif
#include <algorithm>
#include <numeric>
#include <utility>

namespace Ember
{
	namespace
	{
		void SDLCALL ChosenFiles(void* data, const char* const* list, int)
		{
			std::unique_ptr<std::promise<FileIds>> result(static_cast<std::promise<FileIds>*>(data));
			FileIds paths;
			if (list)
			{
				for (; *list; ++list)
				{
					paths.emplace_back(*list);
				}
			}
			result->set_value(std::move(paths));
		}

		int GetCategory(const File& file)
		{
			if (ImageFile(file.name)) return 1;
			if (ModelFile(file.name)) return 2;
			if (TextFile(file.name)) return 3;
			if (Extension(file.name) == ".pdf" || ArchiveFile(file.name)) return 4;
			return 5;
		}
		void Beside(float needed = 90)
		{
			if (ImGui::GetItemRectMax().x + needed < ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x) ImGui::SameLine();
		}
		void Fitted(const std::string& text, float width)
		{
			ImVec2 origin = ImGui::GetCursorScreenPos();
			auto end = origin + ImVec2(width, ImGui::GetTextLineHeight());
			ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(), origin, end, end.x, text.c_str(), nullptr, nullptr);
			ImGui::Dummy(end - origin);
			ImGui::SetItemTooltip("%s", text.c_str());
		}
	}

	void Browser::ShowError(const std::string& text)
	{
		problem = text;
		ReportFailure("Vault", text);
	}

	void Browser::Choose(Picker mode)
	{
		if (chosen.valid()) return;
		auto* promise = new std::promise<FileIds>();
		chosen = promise->get_future();
		picker = mode;
		archiveNumber = chatSession.Current().archiveNumber;
		if (mode == Picker::Attach) SDL_ShowOpenFileDialog(ChosenFiles, promise, nullptr, nullptr, 0, nullptr, true);
		else if (mode == Picker::Export && targets.size() == 1)
		{
			SDL_ShowSaveFileDialog(ChosenFiles, promise, nullptr, nullptr, 0, vault.ById(targets.front()).name.c_str());
		}
		else
		{
			auto initial = Utf8(vault.root.parent_path() / "Assets");
			SDL_ShowOpenFolderDialog(ChosenFiles, promise, nullptr, mode == Picker::Destination ? initial.c_str() : nullptr, false);
		}
	}

	void Browser::ProcessPicker()
	{
		if (!chosen.valid() || chosen.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
		auto paths = chosen.get();
		if (paths.empty()) return;
		if (archiveNumber != chatSession.Current().archiveNumber)
		{
			ShowError("The conversation was archived. Select the files again.");
			return;
		}
		if (picker == Picker::Attach)
		{
			for (auto& path : paths)
			{
				Attach(path);
			}
		}
		else if (picker == Picker::Destination)
		{
			const auto relative = vault.ProjectRelative(fs::canonical(Native(paths.front())));
			if (!FileSystemProperties::Instance()->CanUserWrite(relative))
			{
				throw std::runtime_error("Choose a writable folder inside the Library.");
			}
			folder = relative;
		}
		else
		{
			for (auto& id : targets)
			{
				auto& item = vault.ById(id);
				auto dest = Native(paths.front());
				if (targets.size() > 1) dest /= Native(item.name);
				auto relative = LowerCase(vault.ProjectRelative(fs::weakly_canonical(dest)));
				if (InVault(dest) || relative.starts_with("assets/") || relative.starts_with("packages/"))
				{
					throw std::runtime_error("Choose an external location. Use Import to Library for project assets.");
				}
				if (fs::exists(dest)) throw std::runtime_error("Choose an unused filename.");
				fs::copy_file(vault.Path(item), dest);
			}
		}
	}

	void Browser::Reuse(const std::string& id)
	{
		auto& chat = chatSession.Current();
		if (!std::ranges::contains(chat.attached, id)) chat.attached.push_back(id);
		visible = false;
		chatSession.SaveVault();
	}
	void Browser::Attach(const std::string& path)
	{
		try
		{
			chatSession.Attach(Native(path));
			visible = false;
		}
		catch (...)
		{
			ShowError("Could not attach the file. Check its location and permissions.");
		}
	}
	bool Browser::Drop(const char* path, float x, float y)
	{
		if (!vault.Enabled() || ImGui::GetFrameCount() - lastFrame > 1 || x < left || x > right || y < top || y > bottom) return false;
		Attach(path);
		return true;
	}
	void Browser::Begin()
	{
		if (!vault.Enabled()) return;
		auto* window = ImGui::GetCurrentWindow();
		left = window->Pos.x;
		top = window->Pos.y;
		if (!(ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_ViewportsEnable))
		{
			auto* sdl = SDL_GetKeyboardFocus();
			int x = 0, y = 0;
			if (sdl && SDL_GetWindowPosition(sdl, &x, &y))
			{
				left += x;
				top += y;
			}
		}
		right = left + window->Size.x;
		bottom = top + window->Size.y;
		lastFrame = ImGui::GetFrameCount();
		for (auto handle : retired)
		{
			Graphics::Destroy(handle);
		}
		retired.clear();
		std::erase_if(cache, [&](auto& entry)
		{
			if (entry.second.frame + 45 >= lastFrame) return false;
			if (entry.second.id) Graphics::Destroy(entry.second.id);
			return true;
		});
		try
		{
			ProcessPicker();
			if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup) &&
				ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_V, false) && !SDL_HasClipboardText())
			{
				auto pic = Clipboard();
				if (pic.width) Reuse(vault.Store("Clipboard.png", pic.Png(), false).id);
			}
		}
		catch (const std::system_error&)
		{
			ShowError("Cannot access the selected location.");
		}
		catch (const std::exception& e)
		{
			ShowError(e.what());
		}
#ifdef _WIN32
		if (media.window && !IsWindow((HWND)media.window)) media.Stop();
#endif
	}

	void Browser::Finish()
	{
		if (!vault.Enabled()) return;
		auto* window = ImGui::GetCurrentWindow();
		if (vault.drag && ImGui::BeginDragDropTargetCustom(window->Rect(), window->GetID("##attachFiles")))
		{
			for (auto type : {"ContentBrowserItem", "LibraryPaths", "ScriptPath"})
			{
				if (ImGui::AcceptDragDropPayload(type))
				{
					for (auto& path : vault.drag())
					{
						Attach(path);
					}
				}
			}
			ImGui::EndDragDropTarget();
		}
		DrawModal();
	}

	void Browser::AttachButton(float size)
	{
		auto& chat = chatSession.Current();
		ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, size * .5f);
		ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.f);
		ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(0, 0, 0, 0));
		const bool pressed = ImGui::Button("+", {size, size});
		ImGui::PopStyleColor();
		ImGui::PopStyleVar(2);
		if (pressed) ImGui::OpenPopup("##add");
		ImGui::SetItemTooltip("Attach files, paste an image or generate images");
		if (ImGui::BeginPopup("##add"))
		{
			if (ImGui::MenuItem("Add skill", "$", false, !chat.image)) chat.addSkill = true;
			if (ImGui::MenuItem("Attach files...")) Choose(Picker::Attach);
			if (ImGui::MenuItem("Paste image", "Ctrl+V"))
			{
				try
				{
					auto pic = Clipboard();
					if (!pic.width) throw std::runtime_error("No image available on the clipboard.");
					Reuse(vault.Store("Clipboard.png", pic.Png(), false).id);
				}
				catch (...)
				{
					ShowError("No readable clipboard image.");
				}
			}
			if (ImGui::MenuItem("From Vault...")) visible = true;
			if (ImGui::MenuItem("Generate images", nullptr, bool(chat.image), !chat.task))
			{
				if (chat.image) chat.image.reset();
				else chat.image = ai.GetImages();
			}
			ImGui::EndPopup();
		}
	}

	bool Browser::HasControls() const
	{
		const auto& chat = chatSession.Current();
		return chat.image || !chat.attached.empty() || !problem.empty() || !vault.error.empty();
	}

	void Browser::Controls()
	{
		auto& chat = chatSession.Current();
		auto h = ImGui::GetFrameHeight();
		if (ImGui::BeginChild("##attachments", {0, h + ImGui::GetStyle().ScrollbarSize}, ImGuiChildFlags_None,
				ImGuiWindowFlags_HorizontalScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
		{
			bool sameLine = false;
			if (chat.image)
			{
				sameLine = true;
				if (ImGui::Button("Image settings")) ImGui::OpenPopup("##imageOptions");
				ImGui::SetNextWindowSizeConstraints({260, 0}, {480, ImGui::GetIO().DisplaySize.y * .8f});
				if (ImGui::BeginPopup("##imageOptions"))
				{
					EmberSettings::ImageControls(ai, *chat.image);
					ImGui::EndPopup();
				}
				ImGui::SameLine();
				if (ImGui::Button("x##exitImage")) chat.image.reset();
			}
			if (!problem.empty() || !vault.error.empty())
			{
				if (sameLine)
				{
					ImGui::SameLine();
				}
				sameLine = true;
				ImGui::TextColored({1, .65f, .35f, 1}, "%s", problem.empty() ? vault.error.c_str() : problem.c_str());
				ImGui::SameLine();
				if (ImGui::Button("Dismiss"))
				{
					problem.clear();
					vault.error.clear();
				}
			}
			for (auto it = chat.attached.begin(); it != chat.attached.end();)
			{
				auto found = vault.files.find(*it);
				ImGui::PushID(it->c_str());
				if (sameLine)
				{
					ImGui::SameLine();
				}
				sameLine = true;
				bool remove = ImGui::Button("x");
				ImGui::SetItemTooltip("Remove from message");
				ImGui::SameLine(0, 2);
				if (found != vault.files.end())
				{
					auto& file = vault.ById(*it);
					const bool image = chat.image || WantsImage(chat.draft);
					auto description = image ? (ImageFile(file.name) ? "Reference image" : "Unavailable - images only")
											 : vault.Describe(file, ai.Active());
					auto name = file.name;
					if (name.size() > 28)
					{
						size_t end = 25;
						while ((name[end] & 0xc0) == 0x80)
						{
							--end;
						}
						name.resize(end);
						name += "...";
					}
					if (ImGui::Button((name + "  " + description).c_str())) Open(Action::Preview, {*it});
					ImGui::SetItemTooltip("%s\n%s", file.name.c_str(), description.c_str());
				}
				else ImGui::TextDisabled("Missing file");
				ImGui::PopID();
				if (remove) it = chat.attached.erase(it);
				else ++it;
			}
		}
		ImGui::EndChild();
	}

	bool Browser::Submit()
	{
		const auto& chat = chatSession.Current();
		if (!chat.image && !WantsImage(chat.draft))
		{
			for (auto& id : chat.attached)
			{
				if (!vault.files.contains(id)) continue;
				auto description = vault.Describe(vault.ById(id), ai.Active());
				if (description.contains("Metadata only") || description.contains("details only") ||
					description.contains("Archive listing") || description.contains("Extracted text"))
				{
					archiveNumber = chat.archiveNumber;
					targets = chat.attached;
					pending = Action::Review;
					return false;
				}
			}
		}
		return chatSession.Send();
	}
	void Browser::Retry()
	{
		archiveNumber = chatSession.Current().archiveNumber;
		pending = Action::Retry;
	}
	void Browser::Snippet(int turn, std::string language, std::string text)
	{
		static const std::map<std::string, std::string> suffixes = {{"c#", "cs"}, {"csharp", "cs"}, {"python", "py"}, {"javascript", "js"}, {"hlsl", "shader"}, {"plain text", "txt"}};
		auto lang = LowerCase(language);
		if (suffixes.contains(lang)) lang = suffixes.at(lang);
		if (!ValidFileName(lang) || lang.size() > 14) lang = "txt";
		filename = "Snippet." + lang;
		turnIndex = turn;
		archiveNumber = chatSession.Current().archiveNumber;
		body = std::move(text);
		pending = Action::Snippet;
	}

	void Browser::Open(Action action, FileIds ids)
	{
		if (ids.empty() || chosen.valid()) return;
		targets = std::move(ids);
		pending = action;
		filename = vault.ById(targets.front()).name;
		if (action == Action::Import) folder = vault.destination ? vault.destination() : "Assets";
	}

	void Browser::FileActions(File& file)
	{
		if (ImGui::SmallButton("Preview")) Open(Action::Preview, {file.id});
		Beside();
		if (ImGui::SmallButton("Reuse")) Reuse(file.id);
		Beside();
		if (ImGui::SmallButton("Save as..."))
		{
			targets = {file.id};
			Choose(Picker::Export);
		}
		if (file.asset.empty())
		{
			Beside(140);
			ImGui::BeginDisabled(!Importable(file.name));
			if (ImGui::SmallButton("Import to Library")) Open(Action::Import, {file.id});
			ImGui::EndDisabled();
			if (!Importable(file.name) && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
			{
				ImGui::SetTooltip("The Library has no importer for this format.");
			}
		}
		else
		{
			Beside(130);
			if (ImGui::SmallButton("Show in Library"))
			{
				auto path = vault.resolve(file.asset);
				if (path.empty()) ShowError("The Library file is missing.");
				else vault.reveal(path);
			}
		}
	}

	void Browser::DrawItem(File& file, bool selectable, bool tile)
	{
		auto path = vault.Path(file);
		auto live = fs::is_regular_file(path);
		const auto name = file.asset.empty() || !live ? file.name : Utf8(path.filename());
		if (selectable)
		{
			bool on = selected.contains(file.id);
			if (ImGui::Checkbox("##select", &on))
			{
				if (on) selected.insert(file.id);
				else selected.erase(file.id);
			}
			ImGui::SameLine();
		}
		const auto width = ImMax(1.f, ImGui::GetContentRegionAvail().x);
		Fitted(name, width);
		auto info = live ? SizeLabel(fs::file_size(path)) : "Missing";
		if (!file.asset.empty()) info += "  In Library";
		if (file.version > 1) info += "  v" + std::to_string(file.version);
		ImGui::TextDisabled("%s", info.c_str());
		if (live && (tile || ImageFile(name) || ModelFile(name)))
		{
			const bool icon = !ImageFile(name) && !ModelFile(name);
			auto& entry = cache[icon ? "icon" + Extension(name) : file.id];
			if (!entry.frame && ImGui::IsRectVisible({width, 180}))
			{
				entry.frame = lastFrame;
				try
				{
					auto pic = icon ? FileIcon(name) : ModelFile(name) ? MeshPreview(path).Render(320)
																	   : LoadPicture(path, selectable ? 256 : 640);
					if (pic.width)
					{
						entry.id = Graphics::CreateTexture(pic.width, pic.height, pic.rgba.data());
						entry.w = pic.width;
						entry.h = pic.height;
					}
				}
				catch (...)
				{
					entry.id = 0;
				}
			}
			if (entry.frame) entry.frame = lastFrame;
			if (entry.id)
			{
				const float scale = std::min({1.f, width / entry.w, (tile ? 100.f : selectable ? 54.f
																							   : 240.f) /
						entry.h});
				ImGui::Image(Graphics::UiTexture(entry.id), {entry.w * scale, entry.h * scale});
				if (ImGui::IsItemClicked()) Open(Action::Preview, {file.id});
			}
			else if (entry.frame) ImGui::TextDisabled("%s", icon ? Extension(name).c_str() : "Preview unavailable");
			else ImGui::Dummy({width, 48});
		}
		if (live && selectable)
		{
			if (ImGui::SmallButton("Preview")) Open(Action::Preview, {file.id});
			Beside();
			if (ImGui::SmallButton("Reuse")) Reuse(file.id);
		}
		else if (live) FileActions(file);
	}

	void Browser::Cards(const FileIds& ids)
	{
		for (auto& id : ids)
		{
			ImGui::PushID(id.c_str());
			ImGui::Separator();
			try
			{
				if (vault.files.contains(id)) DrawItem(vault.ById(id), false, false);
				else ImGui::TextDisabled("File removed");
			}
			catch (...)
			{
				ImGui::TextDisabled("Preview unavailable");
			}
			ImGui::PopID();
		}
	}

	void Browser::SearchArchives()
	{
		archiveMatches.clear();
		archiveStatus.clear();
		for (const auto& id : vault.Archives())
		{
			try
			{
				auto data = vault.ReadArchive(id);
				const auto query = LowerCase(archiveQuery);
				if (!query.empty() && !LowerCase(id).contains(query) && !LowerCase(data.dump()).contains(query)) continue;
				auto title = data.at("title").get<std::string>();
				if (title.empty()) title = "Untitled";
				archiveMatches.emplace_back(id, std::move(title));
			}
			catch (const std::exception&)
			{
				archiveStatus = "Some archives could not be read.";
			}
		}
	}

	bool Browser::DrawWebResearch(const std::vector<WebRecord>& records)
	{
		bool toggled = false;
		for (const auto& record : records)
		{
			ImGui::PushID(&record);
			auto pos = ImGui::GetCursorScreenPos();
			const float size = ImGui::GetTextLineHeight();
			Mascot::DrawActivity(Activity::Web, pos, size);
			ImGui::Dummy({size, size});
			ImGui::SameLine();
			const auto duration = record.pending ? "In progress" : FormatDuration(record.elapsedMs / 1000);
			const bool expanded = ImGui::TreeNodeEx("web", ImGuiTreeNodeFlags_SpanAvailWidth,
				"Web Research   %s   %s", record.author.c_str(), duration.c_str());
			toggled |= ImGui::IsItemToggledOpen();
			if (expanded)
			{
				ImGui::TextWrapped("%s", record.query.c_str());
				ImGui::TextWrapped("%s", record.findings.c_str());
				ImGui::TreePop();
			}
			for (const auto& source : record.sources)
			{
				ImGui::PushID(&source);
				ImGui::PushTextWrapPos(0);
				if (ImGui::TextLink(source.title.c_str())) SDL_OpenURL(source.url.c_str());
				ImGui::PopTextWrapPos();
				ImGui::SetItemTooltip("%s", source.url.c_str());
				if (expanded) ImGui::TextWrapped("%s", source.url.c_str());
				ImGui::PopID();
				if (!expanded) break;
			}
			ImGui::PopID();
		}
		return toggled;
	}

	void Browser::DrawArchives()
	{
		if (archiveId.empty())
		{
			ImGui::SetNextItemWidth(-1);
			if (ImGui::InputTextWithHint("##archiveSearch", "Search archives", &archiveQuery)) SearchArchives();
			if (archiveMatches.empty()) ImGui::TextDisabled("No matching archives");
			if (ImGui::BeginChild("Archive list"))
			{
				for (const auto& [id, title] : archiveMatches)
				{
					auto label = id.substr(0, 19);
					if (label.size() == 19)
					{
						label[10] = ' ';
						label[13] = label[16] = ':';
					}
					label += "    " + title;
					if (!ImGui::Selectable((label + "##" + id).c_str())) continue;
					try
					{
						auto data = vault.ReadArchive(id);
						archiveText = Vault::Transcript(data, false);
						archiveWeb.clear();
						for (const auto& row : data.at("turns"))
						{
							archiveWeb.append_range(ReadWebHistory(row));
						}
						for (const auto& [key, name] : data.at("files").items())
						{
							if (!vault.files.contains(key) || !fs::is_regular_file(vault.Path(vault.files.at(key))))
							{
								archiveText += "\nMissing file: " + name.get<std::string>() + "\n";
							}
						}
						archiveId = id;
						archiveStatus.clear();
					}
					catch (const std::exception&)
					{
						archiveStatus = "Could not read the archive.";
					}
				}
			}
			ImGui::EndChild();
			return;
		}
		if (ImGui::SmallButton("Back to archives"))
		{
			archiveId.clear();
			archiveText.clear();
			archiveWeb.clear();
			archiveStatus.clear();
			return;
		}
		ImGui::SameLine();
		if (ImGui::SmallButton("Export Markdown")) archiveStatus = "Saved " + vault.ExportArchive(archiveId);
		if (ImGui::BeginChild("Archive transcript"))
		{
			ImGui::PushTextWrapPos(0);
			DrawWebResearch(archiveWeb);
			ImGui::TextUnformatted(archiveText.c_str());
			ImGui::PopTextWrapPos();
		}
		ImGui::EndChild();
	}

	void Browser::Draw()
	{
		if (ImGui::SmallButton(showingArchives ? "Back to files" : "Archives"))
		{
			showingArchives = !showingArchives;
			archiveId.clear();
			archiveStatus.clear();
			archiveText.clear();
			archiveWeb.clear();
			if (showingArchives)
			{
				try { SearchArchives(); }
				catch (const std::exception&) { archiveStatus = "Cannot list archives."; }
			}
		}
		if (showingArchives)
		{
			if (!archiveStatus.empty()) ImGui::TextWrapped("%s", archiveStatus.c_str());
			try { DrawArchives(); }
			catch (const std::exception& e) { archiveStatus = e.what(); }
			return;
		}
		auto width = ImGui::GetContentRegionAvail().x;
		ImGui::SetNextItemWidth(-1);
		ImGui::InputTextWithHint("##searchVault", "Search by filename or extension", &search);
		ImGui::SetNextItemWidth(width * .32f);
		ImGui::Combo("##scope", &filter, "All files\0Generated\0Attachments\0");
		ImGui::SameLine();
		ImGui::SetNextItemWidth(width * .28f);
		ImGui::Combo("##type", &type, "All types\0Images\0Models\0Text / Code\0Documents\0Others\0");
		ImGui::SameLine();
		ImGui::SetNextItemWidth(-1);
		ImGui::Combo("##sort", &sort, "Newest\0Name\0Largest\0Oldest\0");
		if (ImGui::SmallButton(grid ? "List" : "Grid")) grid = !grid;
		ImGui::SameLine();
		if (ImGui::SmallButton("Open in Explorer"))
		{
#ifdef _WIN32
			ShellExecuteW(nullptr, L"open", vault.root.c_str(), nullptr, nullptr, SW_SHOW);
#else
			Mac::Open(vault.root);
#endif
		}
		if (!problem.empty() || !vault.error.empty())
		{
			ImGui::TextWrapped("%s", problem.empty() ? vault.error.c_str() : problem.c_str());
			if (ImGui::SmallButton("Dismiss"))
			{
				problem.clear();
				vault.error.clear();
			}
		}
		uint64_t total = 0;
		std::map<std::string, uint64_t> sizes;
		std::vector<File*> items;
		for (auto& [id, file] : vault.files)
		{
			if (!file.asset.empty()) continue;
			uint64_t size = 0;
			try
			{
				size = fs::file_size(vault.Path(file));
			}
			catch (...)
			{
			}
			sizes[id] = size;
			total += size;
			if ((filter == 1 && !file.generated) || (filter == 2 && file.generated) || (type && GetCategory(file) != type) ||
				!LowerCase(file.name).contains(LowerCase(search))) continue;
			items.push_back(&file);
		}
		std::ranges::sort(items, [&](auto* a, auto* b)
		{
			if (sort == 1) return LowerCase(a->name) < LowerCase(b->name);
			if (sort == 2) return sizes[a->id] > sizes[b->id];
			return sort == 3 ? a->created < b->created : a->created > b->created;
		});
		std::erase_if(selected, [&](auto& id) { return std::ranges::none_of(items, [&](auto* f) { return f->id == id; }); });
		ImGui::TextDisabled("%zu files    %s used    %zu selected", items.size(), SizeLabel(total).c_str(), selected.size());
		if (ImGui::SmallButton("Select all"))
		{
			for (auto* f : items)
			{
				selected.insert(f->id);
			}
		}
		Beside();
		if (ImGui::SmallButton("Clear")) selected.clear();
		if (!selected.empty())
		{
			FileIds ids(selected.begin(), selected.end());
			Beside();
			if (ImGui::SmallButton("Reuse selected"))
			{
				for (auto& id : ids)
				{
					Reuse(id);
				}
			}
			Beside();
			if (ImGui::SmallButton("Save as..."))
			{
				targets = ids;
				Choose(Picker::Export);
			}
			bool supported = std::ranges::all_of(ids, [&](auto& id) { return Importable(vault.ById(id).name); });
			ImGui::BeginDisabled(!supported);
			if (ImGui::SmallButton("Import to Library")) Open(Action::Import, ids);
			ImGui::EndDisabled();
			if (!supported && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
			{
				ImGui::SetTooltip("One or more selected formats have no Library importer.");
			}
			if (ids.size() == 1)
			{
				Beside();
				if (ImGui::SmallButton("Rename")) Open(Action::Rename, ids);
			}
			Beside();
			if (ImGui::SmallButton("Delete")) Open(Action::Delete, ids);
		}
		ImGui::TextDisabled("Sharing the Vault also shares chat history.");
		if (ImGui::BeginChild("##vaultItems"))
		{
			if (items.empty()) ImGui::TextWrapped("No matching files. Drop files onto Ember to attach them to the conversation.");
			int cols = grid ? std::clamp(int(width / 160), 1, 12) : 1;
			if (ImGui::BeginTable("##vaultGrid", cols, ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_BordersInner))
			{
				for (auto* file : items)
				{
					ImGui::TableNextColumn();
					ImGui::PushID(file->id.c_str());
					try
					{
						DrawItem(*file, true, grid);
					}
					catch (...)
					{
						ImGui::TextDisabled("Preview unavailable");
					}
					ImGui::Spacing();
					ImGui::PopID();
				}
				ImGui::EndTable();
			}
		}
		ImGui::EndChild();
	}

	void Browser::Clear()
	{
		ClosePreview();
		for (auto& [id, entry] : cache)
		{
			if (entry.id) Graphics::Destroy(entry.id);
		}
		for (auto id : retired)
		{
			Graphics::Destroy(id);
		}
		cache.clear();
		retired.clear();
	}

	void Browser::ClosePreview()
	{
		if (full.id) retired.push_back(full.id);
		full = {};
		pictureData = {};
		model.reset();
		media.Stop();
		content.clear();
		viewId.clear();
		transcript.Reset();
		jsonPreview.reset();
		jsonError.clear();
		page = pages = 0;
		zoom = 1;
		panX = panY = 0;
		yaw = .55f;
		pitch = .34f;
	}

	void Browser::Upload(Picture pic)
	{
		if (full.id) retired.push_back(full.id);
		full = {};
		pictureData = std::move(pic);
		full = {Graphics::CreateTexture(pictureData.width, pictureData.height, pictureData.rgba.data()), pictureData.width, pictureData.height};
	}
	void Browser::ShowPreview(File& file)
	{
		ClosePreview();
		viewId = file.id;
		auto path = vault.Path(file);
		auto ext = Extension(file.name);
		if (ImageFile(file.name)) Upload(LoadPicture(path));
		else if (ModelFile(file.name))
		{
			model = std::make_unique<MeshPreview>(path);
			Upload(model->Render(720, yaw, pitch));
		}
		else if (ext == ".pdf") Upload(PdfPage(path, 0, pages));
		else if (ArchiveFile(file.name)) content = DescribeDocument(path);
		else if (TextFile(file.name))
		{
			if (fs::file_size(path) > 2 * 1024 * 1024) throw std::runtime_error("Text preview exceeds 2 MiB. Save a copy to view externally.");
			content = GameFiles::Read(path);
			if (ext == ".json")
			{
				jsonPreview = std::make_shared<TextEditor>();
				jsonPreview->SetLanguage(TextEditor::LookupLanguage("JSON"));
				jsonPreview->SetText(content);
				jsonPreview->SetReadOnlyEnabled(true);
				jsonError = JsonDocument::Validate(content, jsonPreview.get());
			}
		}
	}

	void Browser::DrawCanvas()
	{
		ImGui::TextDisabled("%s", model ? "Drag to orbit   Scroll to zoom" : "Drag to pan   Scroll to zoom");
		auto pos = ImGui::GetCursorScreenPos();
		auto room = ImGui::GetContentRegionAvail();
		room.x = ImMax(room.x, 10.f);
		room.y = ImMax(60.f, room.y - ImGui::GetFrameHeightWithSpacing() * 3);
		ImGui::InvisibleButton("##canvas", room);
		if (ImGui::IsItemHovered()) zoom = std::clamp(zoom * powf(1.15f, ImGui::GetIO().MouseWheel), .1f, 16.f);
		if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0))
		{
			auto delta = ImGui::GetIO().MouseDelta;
			if (model && (delta.x || delta.y))
			{
				yaw += delta.x * .01f;
				pitch += delta.y * .01f;
				Upload(model->Render(720, yaw, pitch));
			}
			else
			{
				panX += delta.x;
				panY += delta.y;
			}
		}
		auto scale = ImMin(room.x / full.w, room.y / full.h) * zoom;
		auto half = ImVec2(float(full.w), float(full.h)) * (scale * .5f);
		auto center = pos + room * .5f + ImVec2(panX, panY);
		auto* draw = ImGui::GetWindowDrawList();
		draw->PushClipRect(pos, pos + room, true);
		draw->AddImage(Graphics::UiTexture(full.id), center - half, center + half);
		draw->PopClipRect();
	}

	void Browser::CapturePreview(const Screenshot& shot)
	{
		if (!vault.Enabled() || shot.image.bytes.empty() || !shot.captureId) return;
		auto& chat = chatSession.Current();
		if (shot.source & ~(ai.GetPermissions() | chat.turns.back().plan.once)) return;
		auto& entry = cache["internal/" + std::to_string(shot.captureId)];
		try
		{
			if (!entry.frame)
			{
				entry.frame = lastFrame;
				auto pic = Decode(shot.image.bytes, 512);
				if (!pic.width || !pic.height) return;
				entry.id = Graphics::CreateTexture(pic.width, pic.height, pic.rgba.data());
				entry.w = pic.width;
				entry.h = pic.height;
			}
			entry.frame = lastFrame;
			if (!entry.id) return;
			float scale = std::min({1.f, ImMax(1.f, ImGui::GetContentRegionAvail().x) / entry.w, 7.f * ImGui::GetFontSize() / entry.h});
			ImGui::Image(Graphics::UiTexture(entry.id), {entry.w * scale, entry.h * scale});
			ImGui::SetItemTooltip("%s  |  Click to enlarge", shot.image.name.c_str());
			if (ImGui::IsItemClicked())
			{
				ClosePreview();
				Upload(Decode(shot.image.bytes));
				if (full.id) pending = Action::Capture;
			}
		}
		catch (...)
		{
			ImGui::TextDisabled("Preview unavailable");
		}
	}

	void Browser::DrawPreview(File& file)
	{
		if (viewId != file.id) ShowPreview(file);
		const auto name = file.asset.empty() ? file.name : Utf8(vault.Path(file).filename());
		ImGui::TextWrapped("%s    v%d%s", name.c_str(), file.version, file.asset.empty() ? "" : "    In Library");
		if (ImGui::BeginCombo("##versions", "Versions"))
		{
			for (auto& [id, f] : vault.files)
			{
				if (f.family == file.family)
				{
					ImGui::PushID(id.c_str());
					if (ImGui::Selectable(("v" + std::to_string(f.version) + "   " + f.name).c_str(), id == viewId)) targets = {id};
					ImGui::PopID();
				}
			}
			ImGui::EndCombo();
		}
		Beside(130);
		if (file.asset.empty() && ImGui::SmallButton("Restore as new"))
		{
			auto& copy = vault.Restore(file);
			targets = {copy.id};
			for (auto& t : chatSession.Current().turns)
			{
				if (std::ranges::contains(t.generated, file.id))
				{
					t.generated.push_back(copy.id);
					break;
				}
			}
			chatSession.SaveVault();
		}
		if (full.id)
		{
			if (pages)
			{
				int p = page + 1;
				if (ImGui::SliderInt("Page", &p, 1, pages))
				{
					page = p - 1;
					Upload(PdfPage(vault.Path(file), page, pages));
				}
			}
			if (ImGui::SmallButton("Reset zoom"))
			{
				zoom = 1;
				panX = panY = 0;
			}
			Beside();
			if (ImGui::SmallButton("Copy image")) pictureData.Copy();
			if (ImageFile(file.name))
			{
				auto step = [&](int direction)
				{
					FileIds images;
					for (auto& [id, item] : vault.files)
					{
						if (ImageFile(item.name)) images.push_back(id);
					}
					std::ranges::sort(images, [&](auto& a, auto& b) { return vault.ById(a).created < vault.ById(b).created; });
					int i = int(std::ranges::find(images, file.id) - images.begin());
					targets = {images[(i + direction + int(images.size())) % int(images.size())]};
				};
				Beside();
				if (ImGui::SmallButton("Previous") || ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) step(-1);
				Beside();
				if (ImGui::SmallButton("Next") || ImGui::IsKeyPressed(ImGuiKey_RightArrow)) step(1);
			}
			DrawCanvas();
		}
		else if (jsonPreview)
		{
			JsonDocument::Status(jsonError);
			jsonPreview->Render("##jsonPreview", {0, -3 * ImGui::GetFrameHeightWithSpacing()});
		}
		else if (!content.empty())
		{
			if (ImGui::BeginChild("##content", {0, -3 * ImGui::GetFrameHeightWithSpacing()}))
			{
				const auto ext = Extension(file.name);
				if (ext == ".md" || ext == ".markdown" || TextFile(file.name))
				{
					transcript.Begin();
					const bool code = ext != ".md" && ext != ".markdown" && ext != ".txt" && ext != ".log";
					// Unlinked Markdown resolves images relative to Assets. TXT only needs its filename.
					std::string document;
					if (ext == ".txt") document = file.name;
					else if (!file.asset.empty()) document = Utf8(vault.Path(file));
					transcript.Message(0, false, code ? "```" + ext + "\n" + content + "\n```" : content, nullptr, document);
					transcript.End();
				}
				else ImGui::TextWrapped("%s", content.c_str());
			}
			ImGui::EndChild();
		}
		else
		{
			const auto ext = Extension(file.name);
			ImGui::TextWrapped("%s", vault.Describe(file, ai.Active()).c_str());
			if (ext == ".mp3" || ext == ".wav" || ext == ".mp4" || ext == ".webm" || ext == ".wmv" || ext == ".avi" || ext == ".m4a")
			{
				if (ImGui::Button("Play in media window")) media.Play(vault.Path(file));
				Beside();
				if (ImGui::Button("Stop")) media.Stop();
			}
		}
		if (ImGui::SmallButton("Reuse"))
		{
			Reuse(file.id);
			ImGui::CloseCurrentPopup();
			ClosePreview();
		}
		Beside();
		if (ImGui::SmallButton("Save as...")) Choose(Picker::Export);
		Beside(140);
		if (file.asset.empty() && Importable(file.name) && ImGui::SmallButton("Import to Library"))
		{
			ImGui::CloseCurrentPopup();
			ClosePreview();
			Open(Action::Import, {file.id});
		}
		if (!file.asset.empty() && ImGui::SmallButton("Show in Library"))
		{
			auto path = vault.resolve(file.asset);
			if (path.empty()) throw std::runtime_error("The Library file is missing.");
			vault.reveal(path);
			ImGui::CloseCurrentPopup();
			ClosePreview();
		}
	}

	void Browser::DrawModal()
	{
		static constexpr const char* titles[] = {"", "Preview", "Import to Library", "Delete files?", "Rename file",
			"Save to Vault", "Retry task?", "Review attachments", "Screenshot"};
		if (pending != Action::None)
		{
			active = std::exchange(pending, Action::None);
			problem.clear();
			ImGui::OpenPopup(titles[int(active)]);
		}
		if (active == Action::None) return;
		auto size = ImGui::GetWindowViewport()->WorkSize;
		const bool previewing = active == Action::Preview || active == Action::Capture;
		if (previewing) ImGui::SetNextWindowSize({ImMin(1050.f, size.x * .88f), size.y * .86f}, ImGuiCond_Appearing);
		else ImGui::SetNextWindowSize({ImMin(460.f, size.x * .92f), 0}, ImGuiCond_Always);
		if (!ImGui::BeginPopupModal(titles[int(active)], nullptr, ImGuiWindowFlags_NoSavedSettings))
		{
			ClosePreview();
			active = Action::None;
			return;
		}
		bool done = false;
		try
		{
			if (active == Action::Capture)
			{
				if (ImGui::SmallButton("Reset zoom"))
				{
					zoom = 1;
					panX = panY = 0;
				}
				Beside();
				if (ImGui::SmallButton("Copy image")) pictureData.Copy();
				DrawCanvas();
			}
			if (active == Action::Preview) DrawPreview(vault.ById(targets.front()));
			if (active == Action::Review)
			{
				const auto& chat = chatSession.Current();
				if (archiveNumber != chat.archiveNumber || chat.attached != targets || !ai.Active())
				{
					throw std::runtime_error("The draft or its attachments changed. Cancel and review them again.");
				}
				ImGui::TextWrapped("Ember will send only the listed content for each file to %s.", ai.Active()->endpoint.c_str());
				for (auto& id : targets)
				{
					auto& file = vault.ById(id);
					ImGui::TextWrapped("%s    %s", file.name.c_str(), vault.Describe(file, ai.Active()).c_str());
				}
				if (ImGui::Button("Send as shown")) done = chatSession.Send();
			}
			if (active == Action::Retry)
			{
				ImGui::TextWrapped("Retry the original request? Completed steps may run again. Image generation may incur additional charges.");
				if (ImGui::Button("Retry request") && archiveNumber == chatSession.Current().archiveNumber) done = chatSession.Send(true);
			}
			if (active == Action::Delete)
			{
				ImGui::TextWrapped("Delete %zu file(s) from the Vault? The conversation and any archives referencing them will lose access. Library assets are kept.", targets.size());
				if (ImGui::Button("Delete permanently"))
				{
					for (auto& id : targets)
					{
						if (vault.files.contains(id)) vault.Erase(id);
					}
					selected.clear();
					chatSession.SaveVault();
					done = true;
				}
			}
			if (active == Action::Rename || active == Action::Snippet || active == Action::Import)
			{
				if (active == Action::Import)
				{
					ImGui::TextWrapped("Move %zu file(s) to the Library. Only successfully imported files leave the Vault.", targets.size());
					ImGui::InputText("Folder", &folder);
					if (ImGui::Button("Choose folder...")) Choose(Picker::Destination);
					if (targets.size() > 1)
					{
						for (auto& id : targets)
						{
							ImGui::BulletText("%s", vault.ById(id).name.c_str());
						}
					}
				}
				if (active != Action::Import || targets.size() == 1) ImGui::InputText("Filename", &filename);
				if (active == Action::Snippet && ImGui::Button("Save"))
				{
					auto& chat = chatSession.Current();
					if (chat.archiveNumber != archiveNumber) throw std::runtime_error("The conversation was archived.");
					chatSession.Deliver(chat, chat.turns.at(turnIndex), filename, body);
					body.clear();
					done = true;
				}
				if (active == Action::Rename && ImGui::Button("Rename"))
				{
					vault.Rename(vault.ById(targets.front()), filename);
					chatSession.SaveVault();
					done = true;
				}
				if (active == Action::Import)
				{
					bool code = std::ranges::any_of(targets, [&](auto& id) { return SourceCode(vault.ById(id).name); });
					if (code) ImGui::TextWrapped("Scripts and shaders may compile and execute. Review the source before importing.");
					ImGui::BeginDisabled(chosen.valid());
					bool confirm = ImGui::Button("Confirm import");
					ImGui::EndDisabled();
					if (confirm)
					{
						if (targets.size() == 1 && !ValidFileName(filename)) throw std::runtime_error("Choose a valid filename.");
						for (auto& id : targets)
						{
							auto& f = vault.ById(id);
							if (f.asset.empty()) chatSession.Transfer(id, folder + "/" + (targets.size() == 1 ? filename : f.name));
						}
						selected.clear();
						done = true;
					}
				}
			}
		}
		catch (const std::system_error&)
		{
			problem = "Check the file location, available space and write permissions.";
		}
		catch (const Json::exception&)
		{
			problem = "The file or its Library metadata could not be verified.";
		}
		catch (const std::exception& e)
		{
			problem = e.what();
		}
		catch (...)
		{
			problem = "This file could not be opened.";
		}
		if (!problem.empty()) ImGui::TextWrapped("%s", problem.c_str());
		Beside();
		if (ImGui::Button(previewing ? "Close" : "Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) done = true;
		if (done)
		{
			ImGui::CloseCurrentPopup();
			ClosePreview();
			active = Action::None;
			problem.clear();
		}
		ImGui::EndPopup();
	}
}
