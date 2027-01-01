#define NOMINMAX
#define IMGUI_DEFINE_MATH_OPERATORS
#include "WindowVault.h"
#include "VaultModelGPU.h"
#include "VaultPlayback.h"
#include <ImGui/imgui_internal.h>
#include <algorithm>
#include <cmath>
#include <format>

using namespace Ember;
using namespace AssetVault;

namespace
{
	float LabelButtonWidth(const char* label)
	{
		const ImGuiStyle& style = ImGui::GetStyle();
		return ImGui::GetFontSize() + style.ItemInnerSpacing.x + ImGui::CalcTextSize(label).x + 2 * style.FramePadding.x;
	}

	// The icon also names the button, so its text can change.
	bool LabelButton(const char* icon, const char* label)
	{
		const ImGuiStyle& style = ImGui::GetStyle();
		const float size = ImGui::GetFontSize();
		ImGui::PushID(icon);
		const bool pressed = ImGui::Button("##Button", {LabelButtonWidth(label), ImGui::GetFrameHeight()});
		ImGui::PopID();
		const ImU32 tint = ImGui::GetColorU32(ImGuiCol_Text);
		const ImVec2 start = ImGui::GetItemRectMin() + style.FramePadding;
		ImDrawList* draw = ImGui::GetWindowDrawList();
		draw->AddImage(ImGui::GetLabelIcon(icon), start, start + ImVec2(size, size), {0, 0}, {1, 1}, tint);
		draw->AddText(start + ImVec2(size + style.ItemInnerSpacing.x, 0), tint, label);
		return pressed;
	}
}

WindowVault::WindowVault(ModuleAI& module, ModuleAudio& audio, Ember::Vault* bridge)
	: PanelEditor("Vault"), ai(module), audio(audio), library(bridge)
{
	constexpr ImGuiWindowFlags fixed = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
	AddPanel("Categories", [this] { Categories(); });
	AddPanel("Assets", [this] { DrawAssets(); }, fixed);
	AddPanel("Preview", [this] { DrawPreview(); });
	AddPanel("Details", [this] { DrawDetails(); });
}

void WindowVault::BuildLayout(ImGuiID root)
{
	ImGuiID center = root;
	const ImGuiID left = ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, .17f, nullptr, &center);
	ImGuiID right = ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, .39f, nullptr, &center);
	const ImGuiID bottom = ImGui::DockBuilderSplitNode(right, ImGuiDir_Down, .45f, nullptr, &right);
	// A central node absorbs the entire resize, leaving the grid only a few pixels
	// when a full-width tab becomes a smaller window. Keep the split ratios instead.
	ImGuiDockNode* assets = ImGui::DockBuilderGetNode(center);
	assets->SetLocalFlags(assets->LocalFlags & ~ImGuiDockNodeFlags_CentralNode);
	DockPanel("Categories", left);
	DockPanel("Assets", center);
	DockPanel("Preview", right);
	DockPanel("Details", bottom);

	for (const ImGuiID id : {left, center, right, bottom})
	{
		ImGuiDockNode* node = ImGui::DockBuilderGetNode(id);
		node->SetLocalFlags(node->LocalFlags | ImGuiDockNodeFlags_HiddenTabBar);
	}
}

void WindowVault::BeginFrame()
{
	previewVisible = false;
	UpdateResults();
}

void WindowVault::DrawTools()
{
	lastFrame = ImGui::GetFrameCount();
	const ImGuiStyle& style = ImGui::GetStyle();
	const float right = ImGui::GetWindowWidth() - ImGui::GetCursorPosX();
	ImGui::BeginDisabled(catalog.root.empty());
	if (LabelButton("Vault.Add", "Add")) ImGui::OpenPopup("Add");
	ImGui::SetItemTooltip("Add files or folders to the Vault");
	AddPopup();
	ImGui::SameLine();
	DrawImportButton();
	ImGui::SameLine(0, style.ItemSpacing.x * 3);
	const float actionsWidth = ImGui::CalcTextSize("Suggest Tags").x + ImGui::CalcTextSize("Rename Tag").x +
		ImGui::CalcTextSize("Open in Explorer").x + 6 * style.FramePadding.x + 2 * style.ItemSpacing.x;
	if (ImGui::GetCursorPosX() + actionsWidth <= right)
	{
		const bool indexed = discoveries.files.empty();
		ImGui::BeginDisabled(!indexed && !tagging.running && !tagging.review);
		if (ImGui::Button("Suggest Tags")) SuggestTags();
		ImGui::EndDisabled();
		ImGui::SetItemTooltip("Let Ember suggest tags for your assets");
		ImGui::SameLine();
		ImGui::BeginDisabled(!indexed);
		if (ImGui::Button("Rename Tag")) dialog = "Rename tag";
		ImGui::EndDisabled();
		ImGui::SetItemTooltip("Rename a tag on every asset in the Vault");
		ImGui::SameLine();
		if (ImGui::Button("Open in Explorer")) OpenFolder();
	}
	else
	{
		if (ImGui::Button("More")) ImGui::OpenPopup("##More");
		if (ImGui::BeginPopup("##More"))
		{
			DrawOptions();
			ImGui::EndPopup();
		}
	}
	ImGui::EndDisabled();
}

void WindowVault::DrawImportButton()
{
	if (!library) return;
	const bool ready = SelectionReady();
	const bool available = ready && std::ranges::any_of(selected, [this](const std::string& path)
	{
		return CanImport(DisplayAsset(path));
	});
	const std::string label = selected.size() > 1 ? std::format("Import ({})", selected.size()) : "Import";
	ImGui::BeginDisabled(!available);
	const bool pressed = LabelButton("Vault.Import", label.c_str());
	ImGui::EndDisabled();
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
	{
		ImGui::SetTooltip("%s", ready ? "Import the selection to the Library" : "Import available when indexing finishes");
	}
	if (pressed) ImportInto(library->destination());
}

void WindowVault::DrawAssets()
{
	if (DrawUnavailable()) return;
	SearchBar();
	if (dirty) Filter();
	DrawMessages();

	const ImGuiStyle& style = ImGui::GetStyle();
	const float line = ImGui::GetFrameHeight();
	const ImVec2 room = ImGui::GetContentRegionAvail();
	const float slider = std::min(ImGui::GetFontSize() * 6, room.x - 2 * (line + style.ItemSpacing.x));
	const float zoom = slider + 2 * (line + style.ItemSpacing.x);
	const bool beside = room.x > 2 * zoom;
	const FooterLayout footer = MeasureFooter(beside ? room.x - zoom - style.ItemSpacing.x : room.x);
	const int rows = footer.rows + (beside || slider < line ? 0 : 1);
	const float height = std::max(30.f, room.y - rows * ImGui::GetFrameHeightWithSpacing());
	if (ImGui::BeginChild("##browser", {0, height}, ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding))
	{
		if (visible.empty())
		{
			if (catalog.Busy()) ImGui::TextDisabled("Scanning the Vault...");
			else if (catalog.Data().files.empty()) ImGui::TextWrapped("Drop files or folders here, or choose Add on the toolbar.");
			else
			{
				ImGui::TextWrapped("No assets match the current filters.");
				if (ImGui::Button("Clear filters"))
				{
					filter = {};
					dirty = true;
				}
			}
		}
		Browser();
		if (library) LibraryDrop();
	}
	ImGui::EndChild();
	const ImVec2 bottom = ImGui::GetCursorScreenPos();
	Footer(footer);
	if (beside) ImGui::SetCursorScreenPos(bottom + ImVec2(room.x - zoom, 0));
	if (slider >= line) view.DrawZoomSlider(slider);
}

void WindowVault::DrawPreview()
{
	const Asset* item = ShownAsset();
	if (!item)
	{
		ImGui::TextWrapped("Select an asset to preview it.");
		return;
	}
	previewVisible = true;
	LoadSelection(*item);
	// The picture takes the space that the controls below it left in the last frame.
	const float height = std::max(90.f, std::floor(ImGui::GetContentRegionAvail().y - controlsHeight));
	const float start = ImGui::GetCursorPosY();
	ShowPreview(*item, height, false);
	const float used = ImGui::GetCursorPosY() - start;
	controlsHeight = std::max(0.f, used - height - ImGui::GetStyle().ItemSpacing.y);
	if (used <= 0) ImGui::TextWrapped("This file has no preview.");
}

void WindowVault::DrawDetails()
{
	const Asset* item = ShownAsset();
	if (!item)
	{
		ImGui::TextWrapped("Select an asset to see its details and tags.");
		return;
	}
	LoadSelection(*item);
	AssetHeader(*item);
	AssetDetails(*item);
}
