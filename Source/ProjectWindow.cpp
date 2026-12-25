#define IMGUI_DEFINE_MATH_OPERATORS
#include "ProjectWindow.h"

#include "Globals.h"
#include "EditorLogo.h"
#include "ProjectCreation.h"
#include "ProjectRecycle.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "misc/cpp/imgui_stdlib.h"
#include "External/PugiXml/src/pugixml.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <chrono>
#include <ctime>
#include <memory>
#include <numeric>

namespace fs = std::filesystem;

namespace
{
	constexpr ImU32 muted = IM_COL32(155, 158, 165, 255);
	constexpr ImU32 normal = IM_COL32(218, 220, 225, 255);
	constexpr ImU32 warning = IM_COL32(245, 184, 122, 255);
	constexpr ImU32 background = IM_COL32(31, 31, 32, 255);

	void ConfigureStyle()
	{
		ImGui::StyleColorsDark();
		auto& style = ImGui::GetStyle();
		style.FontSizeBase = 16;
		style.WindowPadding = {16, 16};
		style.FramePadding = {8, 7};
		style.ItemSpacing = {6, 6};
		style.FrameRounding = 4;
		style.WindowRounding = 6;
		style.ChildRounding = 5;
		style.ChildBorderSize = 0;
		style.PopupRounding = 5;
		style.DisabledAlpha = 0.45f;
		auto& colors = style.Colors;
		colors[ImGuiCol_Text] = ImColor(normal);
		colors[ImGuiCol_TextDisabled] = ImColor(muted);
		colors[ImGuiCol_WindowBg] = ImColor(42, 42, 44);
		colors[ImGuiCol_ChildBg] = ImColor(background);
		colors[ImGuiCol_Button] = ImColor(70, 70, 73);
		colors[ImGuiCol_ButtonHovered] = ImColor(85, 86, 90);
		colors[ImGuiCol_ButtonActive] = ImColor(54, 80, 110);
		colors[ImGuiCol_FrameBg] = ImColor(26, 26, 28);
		colors[ImGuiCol_FrameBgHovered] = ImColor(34, 36, 41);
		colors[ImGuiCol_FrameBgActive] = ImColor(24, 26, 30);
		colors[ImGuiCol_TitleBg] = colors[ImGuiCol_TitleBgActive] = ImColor(18, 18, 20);
		colors[ImGuiCol_CheckMark] = ImColor(101, 175, 255);
		colors[ImGuiCol_ModalWindowDimBg] = ImColor(0, 0, 0, 145);
	}

	ImFont* LoadFonts()
	{
		wchar_t windows[MAX_PATH]{};
		GetWindowsDirectoryW(windows, MAX_PATH);
		const auto fonts = fs::path(windows) / "Fonts";
		auto atlas = ImGui::GetIO().Fonts;
		auto load = [&](const char* file, bool merge = false) -> ImFont*
		{
			if (!fs::is_regular_file(fonts / file))
			{
				return nullptr;
			}

			ImFontConfig config;
			config.MergeMode = merge;
			config.Flags |= ImFontFlags_NoLoadError;
			return atlas->AddFontFromFileTTF(Projects::Utf8(fonts / file).c_str(), 16, &config);
		};

		if (!load("segoeui.ttf"))
		{
			atlas->AddFontDefault();
		}
		load("segmdl2.ttf", true);
		return load("segoeuib.ttf");
	}

	Graphics::Handle UploadLogo(SDL_Surface* image, bool mask = false)
	{
		if (!image)
		{
			return 0;
		}
		EditorLogo::Surface rgba(SDL_ConvertSurface(image, SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface);
		if (!rgba)
		{
			return 0;
		}
		if (mask)
		{
			auto* pixels = static_cast<Uint8*>(rgba->pixels);
			for (int y = 0; y < rgba->h; ++y)
			{
				auto* row = pixels + y * rgba->pitch;
				for (int x = 0; x < rgba->w; ++x)
				{
					row[x * 4] = row[x * 4 + 1] = row[x * 4 + 2] = 255;
				}
			}
		}
		return Graphics::CreateTexture(rgba->w, rgba->h, rgba->pixels);
	}

	void Logo(Graphics::Handle texture, ImVec2 pos, float size, bool disabled)
	{
		if (texture)
		{
			ImGui::GetWindowDrawList()->AddImage(Graphics::UiTexture(texture), pos, pos + ImVec2(size, size),
				{0, 0}, {1, 1}, disabled ? IM_COL32(255, 255, 255, 110) : IM_COL32_WHITE);
		}
	}

	bool ActionButton(const char* label, const char* symbol, float width)
	{
		const auto pos = ImGui::GetCursorScreenPos();
		ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2(0.64f, 0.5f));
		const bool pressed = ImGui::Button(label, {width, 34});
		ImGui::PopStyleVar();
		ImGui::GetWindowDrawList()->AddText(pos + ImVec2(9, 9), ImGui::GetColorU32(ImGuiCol_Text), symbol);
		return pressed;
	}

	std::string LocalTime(fs::file_time_type modified)
	{
		if (modified == fs::file_time_type::min())
		{
			return "Missing Date";
		}

		const auto clockTime = std::chrono::clock_cast<std::chrono::system_clock>(modified);
		const auto time = std::chrono::system_clock::to_time_t(clockTime);
		std::tm local{};
		if (localtime_s(&local, &time) != 0)
		{
			return "Unknown Date";
		}

		char buffer[32]{};
		std::strftime(buffer, sizeof(buffer), "%Y-%m-%d %H:%M:%S", &local);
		return buffer;
	}

	std::vector<unsigned> VersionParts(const std::string& version)
	{
		std::vector<unsigned> parts;
		size_t start = 0;
		while (start <= version.size())
		{
			const auto end = version.find('.', start);
			const auto part = version.substr(start, end == std::string::npos ? end : end - start);
			if (part.empty() || part.find_first_not_of("0123456789") != std::string::npos)
			{
				return {};
			}
			unsigned value = 0;
			for (const char digit : part)
			{
				value = value * 10 + unsigned(digit - '0');
			}
			parts.push_back(value);
			if (end == std::string::npos) break;
			start = end + 1;
		}
		return parts;
	}

	int CompareVersions(const std::string& left, const std::string& right)
	{
		const auto first = VersionParts(left);
		const auto second = VersionParts(right);
		if (first.empty() || second.empty())
		{
			const int result = _stricmp(left.c_str(), right.c_str());
			return result < 0 ? -1 : result > 0 ? 1 : 0;
		}
		for (size_t i = 0; i < std::max(first.size(), second.size()); ++i)
		{
			const unsigned a = i < first.size() ? first[i] : 0;
			const unsigned b = i < second.size() ? second[i] : 0;
			if (a != b) return a < b ? -1 : 1;
		}
		return 0;
	}

	using Selection = std::promise<std::string>;

	void SDLCALL BrowserResult(void* data, const char* const* files, int)
	{
		std::unique_ptr<Selection> result(static_cast<Selection*>(data));
		if (!files)
		{
			result->set_exception(std::make_exception_ptr(std::runtime_error(SDL_GetError())));
		}
		else
		{
			result->set_value(*files ? *files : "");
		}
	}
}

ProjectWindow::ProjectWindow(SDL_Window* window) : window(window)
{
	ConfigureStyle();
	bold = LoadFonts();
	if (auto icon = EditorLogo::Load("logo.png"))
	{
		SDL_SetWindowIcon(window, icon.get());
		projectLogo = UploadLogo(icon.get());
	}
	wordmark = UploadLogo(EditorLogo::Load("logotext.png").get());
	const char* base = SDL_GetBasePath();
	if (base)
	{
		const auto file = Projects::FromUtf8(base) / "Resources/icons/ProjectManager/alert-triangle.png";
		EditorLogo::Surface icon(SDL_LoadPNG(Projects::Utf8(file).c_str()), SDL_DestroySurface);
		warningIcon = UploadLogo(icon.get(), true);
	}
	try
	{
		Refresh();
	}
	catch (const std::exception& failure)
	{
		error = failure.what();
	}
}

void ProjectWindow::LoadSorting(const pugi::xml_node& settings)
{
	if (!settings) return;
	const int column = settings.attribute("column").as_int(static_cast<int>(SortColumn::Date));
	sortColumn = column == static_cast<int>(SortColumn::Name) ? SortColumn::Name
		: column == static_cast<int>(SortColumn::Version) ? SortColumn::Version
		: SortColumn::Date;
	sortAscending = settings.attribute("ascending").as_bool(false);
}

void ProjectWindow::SaveSorting(pugi::xml_node settings) const
{
	if (!settings.attribute("column")) settings.append_attribute("column");
	if (!settings.attribute("ascending")) settings.append_attribute("ascending");
	settings.attribute("column") = static_cast<int>(sortColumn);
	settings.attribute("ascending") = sortAscending;
}

void ProjectWindow::Browse(bool importing)
{
	auto selection = std::make_unique<Selection>();
	browser = selection->get_future();
	if (importing)
	{
		static const SDL_DialogFileFilter filter{"Lightsteam project", "lightsteam"};
		SDL_ShowOpenFileDialog(BrowserResult, selection.release(), window, &filter, 1, nullptr, false);
	}
	else
	{
		SDL_ShowOpenFolderDialog(BrowserResult, selection.release(), window, path.c_str(), false);
	}
}

void ProjectWindow::HandleBrowser()
{
	if (!browser.valid() || browser.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
	{
		return;
	}

	try
	{
		const auto choice = browser.get();
		if (choice.empty())
		{
			return;
		}

		error.clear();
		if (pending == Action::None)
		{
			const auto directory = Projects::ImportProject(Projects::FromUtf8(choice));
			SelectProject(directory);
		}
		else
		{
			path = choice;
			automaticPath = false;
		}
	}
	catch (const std::exception& failure)
	{
		error = failure.what();
	}
}

void ProjectWindow::RequestEdit(int index)
{
	const auto& entry = entries[index];
	if (!entry.Available())
	{
		return;
	}
	error.clear();
	if (entry.versionMismatch)
	{
		selected = index;
		pending = Action::OpenMismatch;
		return;
	}
	Edit(entry.root);
}

void ProjectWindow::Edit(const fs::path& directory)
{
	try
	{
		const auto project = Projects::PrepareEditor(directory);
		Projects::UpdateEngineVersion(directory);
		fs::current_path(directory);
		opened = project;
	}
	catch (const std::exception& failure)
	{
		error = failure.what();
	}
}

void ProjectWindow::ProjectFields()
{
	ImGui::TextUnformatted("Project Name");
	ImGui::SetNextItemWidth(-1);
	if (ImGui::IsWindowAppearing())
	{
		ImGui::SetKeyboardFocusHere();
	}

	if (ImGui::InputText("##name", &name, ImGuiInputTextFlags_AutoSelectAll))
	{
		error.clear();
		if (automaticPath)
		{
			path = Projects::Utf8(parentFolder / Projects::FromUtf8(name));
		}
	}

	if (pending == Action::Rename)
	{
		return;
	}

	ImGui::Spacing();
	ImGui::TextUnformatted("Project Path");
	constexpr float browseWidth = 94;
	ImGui::SetNextItemWidth(-browseWidth - ImGui::GetStyle().ItemSpacing.x);
	if (ImGui::InputText("##path", &path))
	{
		automaticPath = false;
		error.clear();
	}
	ImGui::SameLine();
	if (ImGui::Button("Browse", {browseWidth, 0}))
	{
		Browse(false);
	}
}

void ProjectWindow::Refresh(fs::path selection)
{
	entries = Projects::List();
	scrollToSelection = !selection.empty();
	selected = -1;
	for (int i = 0; i < int(entries.size()); ++i)
	{
		if (_wcsicmp(entries[i].root.c_str(), selection.c_str()) == 0)
		{
			selected = i;
		}
	}
}

void ProjectWindow::SelectProject(const fs::path& directory)
{
	Projects::Remember(directory);
	Refresh(directory);
}

const char* ProjectWindow::DialogTitle() const
{
	switch (pending)
	{
		case Action::Create: return "Create New Project";
		case Action::Rename: return "Rename Project";
		case Action::Duplicate: return "Duplicate Project";
		case Action::Delete: return "Delete Project";
		case Action::RemoveMissing: return "Remove Missing Projects";
		case Action::OpenMismatch: return "Open Project?";
		default: return "";
	}
}

void ProjectWindow::Show(Action action)
{
	error.clear();
	recycleFolder = false;
	includeVault = true;
	automaticPath = action == Action::Create || action == Action::Duplicate;
	if (action == Action::Create)
	{
		name = "New Game Project";
	}
	else if (action == Action::Duplicate)
	{
		name = entries[selected].name + " Copy";
	}
	else if (action == Action::Rename)
	{
		name = entries[selected].name;
	}

	if (automaticPath)
	{
		try
		{
			parentFolder = Projects::DefaultDirectory();
			path = Projects::Utf8(parentFolder / Projects::FromUtf8(name));
		}
		catch (const std::exception&)
		{
			automaticPath = false;
			path.clear();
			error = "Documents is unavailable. Choose a project folder with Browse.";
		}
	}

	pending = action;
}

void ProjectWindow::Confirm()
{
	error.clear();
	switch (pending)
	{
		case Action::Create:
		{
			const auto directory = Projects::Create(Projects::FromUtf8(path), name);
			SelectProject(directory);
			Edit(directory);
			break;
		}
		case Action::Rename:
		{
			const auto directory = entries[selected].root;
			Projects::RenameProject(directory, name);
			Refresh(directory);
			break;
		}
		case Action::Duplicate:
		{
			const auto directory = Projects::Duplicate(entries[selected].root, Projects::FromUtf8(path), name, includeVault);
			SelectProject(directory);
			break;
		}
		case Action::Delete:
			if (recycleFolder)
			{
				Projects::Recycle(entries[selected].root);
			}
			Projects::Forget(entries[selected].root);
			Refresh();
			break;
		case Action::RemoveMissing:
			Projects::RemoveMissing();
			Refresh();
			break;
		case Action::OpenMismatch:
			Edit(entries[selected].root);
			break;
		case Action::None:
			break;
	}
}

void ProjectWindow::DrawDialog()
{
	if (pending == Action::None)
	{
		return;
	}

	if (!ImGui::IsPopupOpen(DialogTitle()))
	{
		ImGui::OpenPopup(DialogTitle());
	}

	ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
	ImGui::SetNextWindowSize({526, 0});
	bool open = true;
	bool confirmed = false;
	const auto flags = ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings;
	if (ImGui::BeginPopupModal(DialogTitle(), &open, flags))
	{
		ImGui::BeginDisabled(browser.valid());
		const char* button = "Create";
		if (pending == Action::Delete)
		{
			const auto& entry = entries[selected];
			button = "Delete";
			ImGui::TextWrapped("Remove \"%s\" from the project list?", entry.name.c_str());
			ImGui::TextWrapped("%s", Projects::Utf8(entry.root).c_str());
			ImGui::Spacing();
			if (entry.Available())
			{
				ImGui::Checkbox("Also move the entire project folder to the Recycle Bin", &recycleFolder);
			}
		}
		else if (pending == Action::RemoveMissing)
		{
			button = "Remove Missing";
			ImGui::TextWrapped("Remove all missing projects from the list? Files on disk will be kept.");
		}
		else if (pending == Action::OpenMismatch)
		{
			const auto& entry = entries[selected];
			button = "Open Anyway";
			if (warningIcon)
			{
				const auto icon = ImGui::GetCursorScreenPos();
				ImGui::GetWindowDrawList()->AddImage(Graphics::UiTexture(warningIcon), icon, icon + ImVec2(22, 22), {0, 0}, {1, 1}, warning);
				ImGui::Dummy({22, 22});
				ImGui::SameLine(0, 8);
			}
			ImGui::TextWrapped("This project was made with Lightsteam Engine %s. You are using Lightsteam Engine %s. Open it anyway?",
				entry.version.c_str(), Projects::EngineVersion().c_str());
		}
		else
		{
			ProjectFields();
			if (pending == Action::Rename)
			{
				button = "Rename";
			}
			if (pending == Action::Duplicate)
			{
				button = "Duplicate";
				ImGui::Checkbox("Include Ember's Vault", &includeVault);
				if (includeVault) ImGui::TextWrapped("Sharing this copy also shares chat history and files.");
			}
		}

		if (!error.empty())
		{
			ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(252, 186, 138, 255));
			ImGui::TextWrapped("%s", error.c_str());
			ImGui::PopStyleColor();
		}

		ImGui::Spacing();
		ImGui::Spacing();
		const float width = 134;
		ImGui::SetCursorPosX((ImGui::GetWindowWidth() - 2 * width - 18) * 0.5f);
		if (ImGui::Button(button, {width, 34}))
		{
			try
			{
				Confirm();
				confirmed = true;
				open = false;
			}
			catch (const std::exception& failure)
			{
				error = failure.what();
			}
		}

		ImGui::SameLine(0, 18);
		if (ImGui::Button("Cancel", {width, 34}) || (!browser.valid() && ImGui::IsKeyPressed(ImGuiKey_Escape)))
		{
			open = false;
		}
		ImGui::EndDisabled();
		if (!open)
		{
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
	else
	{
		open = false;
	}

	if (!open)
	{
		if (!confirmed)
		{
			error.clear();
		}
		pending = Action::None;
	}
}

void ProjectWindow::DrawRow(int index)
{
	const auto& entry = entries[index];
	const ImVec2 pos = ImGui::GetCursorScreenPos();
	const ImVec2 size(ImGui::GetContentRegionAvail().x, 74);
	ImGui::PushID(index);
	if (ImGui::InvisibleButton("##project", size, ImGuiButtonFlags_EnableNav))
	{
		if (selected != index)
		{
			error.clear();
		}
		selected = index;
	}
	const bool hovered = ImGui::IsItemHovered();
	const bool active = selected == index;
	if (hovered && active && entry.Available() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
	{
		RequestEdit(index);
	}
	if (active && scrollToSelection)
	{
		ImGui::SetScrollHereY();
	}
	ImGui::PopID();

	if (!ImGui::IsItemVisible())
	{
		return;
	}

	auto draw = ImGui::GetWindowDrawList();
	const float right = pos.x + size.x - 16;
	if (active || hovered)
	{
		const auto color = active ? IM_COL32(44, 75, 110, 255) : IM_COL32(48, 49, 52, 255);
		draw->AddRectFilled(pos, pos + size, color, 5);
	}

	auto tile = pos + ImVec2(10, 7);
	draw->AddRectFilled(tile, tile + ImVec2(60, 60), IM_COL32(47, 57, 75, 255), 8);
	Logo(projectLogo, tile + ImVec2(6, 6), 48, !entry.Available());

	const auto textColor = entry.Available() ? normal : muted;
	const auto detailColor = active ? IM_COL32(196, 216, 240, 255) : muted;
	const float left = pos.x + 86;
	const float baseline = pos.y + 44;
	const auto directory = Projects::Utf8(entry.root);
	const auto date = LocalTime(entry.modified);
	const float dateLeft = right - ImGui::CalcTextSize(date.c_str()).x;
	const float versionLeft = dateLeft - 24 - ImGui::CalcTextSize(entry.version.c_str()).x;
	const bool flagged = entry.Available() && entry.versionMismatch;
	constexpr float warningSize = 16;
	const float warningLeft = versionLeft - 8 - warningSize;
	const float pathRight = flagged ? warningLeft - 16 : versionLeft - 16;

	draw->PushClipRect({left, pos.y}, {right, pos.y + 36}, true);
	draw->AddText(bold, 17, {left, pos.y + 12}, textColor, entry.name.c_str());
	draw->PopClipRect();

	draw->PushClipRect({left, baseline}, {pathRight, pos.y + size.y}, true);
	draw->AddText({left, baseline}, entry.Available() ? detailColor : warning, "\uE188");
	draw->AddText({left + 26, baseline}, detailColor, directory.c_str());
	draw->PopClipRect();
	if (flagged)
	{
		if (warningIcon)
		{
			draw->AddImage(Graphics::UiTexture(warningIcon), {warningLeft, baseline}, {warningLeft + warningSize, baseline + warningSize}, {0, 0}, {1, 1}, warning);
		}
		else
		{
			draw->AddText({warningLeft + 5, baseline}, warning, "!");
		}
	}
	draw->AddText({versionLeft, baseline}, textColor, entry.version.c_str());
	draw->AddText({dateLeft, baseline}, detailColor, date.c_str());

	if (hovered)
	{
		if (flagged && ImGui::IsMouseHoveringRect({warningLeft, baseline}, {warningLeft + warningSize, baseline + warningSize}))
		{
			ImGui::SetTooltip("This project was made with Lightsteam Engine %s. You are using Lightsteam Engine %s.",
				entry.version.c_str(), Projects::EngineVersion().c_str());
		}
		else if (!entry.error.empty())
		{
			ImGui::SetTooltip("%s\n%s", directory.c_str(), entry.error.c_str());
		}
		else if (ImGui::CalcTextSize(directory.c_str()).x > pathRight - left - 42)
		{
			ImGui::SetTooltip("%s", directory.c_str());
		}
	}
}

void ProjectWindow::DrawHeader()
{
	const auto start = ImGui::GetCursorScreenPos();
	const float width = ImGui::GetContentRegionAvail().x;
	const float right = start.x + width - 16;
	const float dateWidth = ImGui::CalcTextSize("0000-00-00 00:00:00").x;
	const float dateLeft = right - dateWidth;
	const float versionWidth = ImMax(96.f, ImGui::CalcTextSize("Version").x + 30.f);
	const float versionLeft = dateLeft - 24 - versionWidth;
	const float nameLeft = start.x + 86;
	const float height = 28;
	ImFont* font = bold ? bold : ImGui::GetFont();
	const float fontSize = bold ? 15.f : ImGui::GetFontSize();
	auto* draw = ImGui::GetWindowDrawList();
	const struct Column
	{
		SortColumn column;
		const char* label;
		float left;
		float right;
	} columns[] = {
		{SortColumn::Name, "Name", nameLeft, versionLeft - 8},
		{SortColumn::Version, "Version", versionLeft, dateLeft - 10},
		{SortColumn::Date, "Date", dateLeft, right},
	};
	for (const auto& column : columns)
	{
		ImGui::SetCursorScreenPos({column.left, start.y});
		ImGui::PushID(static_cast<int>(column.column));
		const bool pressed = ImGui::InvisibleButton("##sort", {ImMax(1.f, column.right - column.left), height});
		ImGui::PopID();
		const bool active = sortColumn == column.column;
		const bool hovered = ImGui::IsItemHovered();
		const ImU32 color = hovered ? IM_COL32(242, 244, 248, 255) : normal;
		const auto labelSize = font->CalcTextSizeA(fontSize, FLT_MAX, 0.f, column.label);
		const ImVec2 labelPos(column.left, start.y + (height - labelSize.y) * .5f);
		draw->AddText(font, fontSize, labelPos, color, column.label);
		if (active)
		{
			const float arrowScale = .75f;
			const float arrowSize = ImGui::GetFontSize() * arrowScale;
			const ImVec2 arrowPos(labelPos.x + labelSize.x + 6, start.y + (height - arrowSize) * .5f);
			ImGui::RenderArrow(draw, arrowPos, color, sortAscending ? ImGuiDir_Up : ImGuiDir_Down, arrowScale);
		}
		if (pressed)
		{
			if (sortColumn == column.column)
			{
				sortAscending = !sortAscending;
			}
			else
			{
				sortColumn = column.column;
				sortAscending = true;
			}
		}
		ImGui::SetItemTooltip("Sort by %s", column.label);
	}
	const auto separator = IM_COL32(76, 79, 86, 255);
	draw->AddLine({versionLeft - 6, start.y + 6}, {versionLeft - 6, start.y + height - 6}, separator);
	draw->AddLine({dateLeft - 6, start.y + 6}, {dateLeft - 6, start.y + height - 6}, separator);
	const float dividerY = start.y + height + 2;
	draw->AddLine({start.x, dividerY}, {start.x + width - 16, dividerY}, separator);
	ImGui::SetCursorScreenPos({start.x, dividerY + 6});
}

void ProjectWindow::DrawProjects()
{
	if (entries.empty())
	{
		const auto center = ImGui::GetCursorScreenPos() + ImGui::GetContentRegionAvail() * 0.5f;
		const auto message = "Create a new project or import project.lightsteam";
		auto draw = ImGui::GetWindowDrawList();
		Logo(projectLogo, center - ImVec2(28, 54), 56, true);
		draw->AddText(center + ImVec2(-ImGui::CalcTextSize(message).x * 0.5f, 20), muted, message);
		return;
	}

	DrawHeader();
	std::vector<int> order(entries.size());
	std::iota(order.begin(), order.end(), 0);
	const auto compare = [&](int left, int right)
	{
		switch (sortColumn)
		{
			case SortColumn::Name:
			{
				const int result = _stricmp(entries[left].name.c_str(), entries[right].name.c_str());
				return result < 0 ? -1 : result > 0 ? 1 : 0;
			}
			case SortColumn::Version:
				return CompareVersions(entries[left].version, entries[right].version);
			case SortColumn::Date:
				if (entries[left].modified == entries[right].modified) return 0;
				return entries[left].modified < entries[right].modified ? -1 : 1;
		}
		return 0;
	};
	std::stable_sort(order.begin(), order.end(), [&](int left, int right)
	{
		const int result = compare(left, right);
		return sortAscending ? result < 0 : result > 0;
	});
	for (const int index : order)
	{
		DrawRow(index);
	}
	scrollToSelection = false;
}

void ProjectWindow::Actions()
{
	const float width = ImGui::GetContentRegionAvail().x;
	ImGui::BeginDisabled(selected < 0 || !entries[selected].Available());
	const bool open = ActionButton("Edit", "\uE104", width);
	if (ActionButton("Rename", "\uE13E", width))
	{
		Show(Action::Rename);
	}
	if (ActionButton("Duplicate", "\uE16F", width))
	{
		Show(Action::Duplicate);
	}
	ImGui::EndDisabled();

	ImGui::BeginDisabled(selected < 0);
	if (ActionButton("Delete", "\uE107", width))
	{
		Show(Action::Delete);
	}
	ImGui::EndDisabled();

	const bool missing = std::ranges::any_of(entries, &Projects::Entry::missing);
	ImGui::BeginDisabled(!missing);
	if (ActionButton("Remove Missing", "\uE108", width))
	{
		Show(Action::RemoveMissing);
	}
	ImGui::EndDisabled();

	if (open)
	{
		RequestEdit(selected);
	}
}

void ProjectWindow::Draw()
{
	const bool hasFocus = SDL_GetKeyboardFocus() == window;
	if (hasFocus && !focused && pending == Action::None && !browser.valid())
	{
		try
		{
			Refresh(selected >= 0 ? entries[selected].root : fs::path{});
		}
		catch (const std::exception& failure)
		{
			error = failure.what();
		}
	}
	focused = hasFocus;
	HandleBrowser();

	const auto viewport = ImGui::GetMainViewport();
	ImGui::SetNextWindowPos(viewport->Pos);
	ImGui::SetNextWindowSize(viewport->Size);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {10, 8});
	ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
	const auto flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove;
	ImGui::Begin("Lightsteam", nullptr, flags);
	ImGui::PopStyleVar(3);

	const auto top = ImGui::GetCursorScreenPos();
	auto draw = ImGui::GetWindowDrawList();
	draw->AddRectFilled(viewport->Pos, viewport->Pos + ImVec2(viewport->Size.x, 48), IM_COL32(21, 21, 23, 255));
	if (wordmark)
	{
		const auto start = top - ImVec2(6, 4);
		draw->AddImage(Graphics::UiTexture(wordmark), start, start + ImVec2(162, 40));
	}
	else
	{
		draw->AddText(bold, 21, top + ImVec2(0, 5), normal, "Lightsteam");
	}
	const auto version = "v" + Projects::EngineVersion();
	const auto versionPos = ImVec2(top.x + 164, viewport->Pos.y + (48 - ImGui::GetTextLineHeight()) * .5f + 5.f);
	draw->AddText(versionPos, muted, version.c_str());

	ImGui::SetCursorPosY(56);
	ImGui::BeginDisabled(browser.valid());
	if (ActionButton("Create", "\uE109", 94))
	{
		Show(Action::Create);
	}
	ImGui::SameLine();
	if (ActionButton("Import", "\uE188", 94))
	{
		Browse(true);
	}

	const float height = ImGui::GetContentRegionAvail().y - 28;
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {6, 6});
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {5, 3});
	if (ImGui::BeginChild("Projects", {-166, height}, ImGuiChildFlags_AlwaysUseWindowPadding))
	{
		DrawProjects();
	}
	ImGui::EndChild();
	ImGui::SameLine();
	if (ImGui::BeginChild("Actions", {0, height}, ImGuiChildFlags_AlwaysUseWindowPadding))
	{
		Actions();
	}
	ImGui::EndChild();
	ImGui::PopStyleVar(2);
	ImGui::EndDisabled();

	const float footer = viewport->Pos.y + viewport->Size.y - 24;
	const float footerRight = viewport->Pos.x + viewport->Size.x - 12;
	if (!error.empty() && pending == Action::None)
	{
		draw->PushClipRect({top.x, footer}, {footerRight, footer + 24}, true);
		draw->AddText({top.x, footer}, warning, error.c_str());
		draw->PopClipRect();
		if (ImGui::IsMouseHoveringRect({top.x, footer}, {footerRight, footer + 24}))
		{
			ImGui::SetTooltip("%s", error.c_str());
		}
	}

	DrawDialog();
	ImGui::End();
}
