#define NOMINMAX
#define IMGUI_DEFINE_MATH_OPERATORS
#include "WindowVault.h"
#include "VaultPlayback.h"
#include "EmberChat.h"
#include <ImGui/imgui_internal.h>
#include <misc/cpp/imgui_stdlib.h>
#include <algorithm>
#include <format>

using namespace Ember;
using namespace AssetVault;

namespace
{
	void PropertyRow(const char* label)
	{
		ImGui::TableNextRow();
		ImGui::TableNextColumn();
		ImGui::PushTextWrapPos(0);
		ImGui::TextDisabled("%s", label);
		ImGui::PopTextWrapPos();
		ImGui::TableNextColumn();
	}

	void Property(const char* label, const std::string& value)
	{
		if (value.empty())
			return;
		PropertyRow(label);
		ImGui::TextWrapped("%s", value.c_str());
	}

	void Folder(const std::string& path)
	{
		PropertyRow("Folder");
		ImGui::BeginGroup();
		ImGui::TextUnformatted("Vault");
		const float gap = ImGui::GetStyle().ItemInnerSpacing.x;
		const float end = ImGui::GetItemRectMin().x + ImGui::GetContentRegionAvail().x;
		const float separator = ImGui::CalcTextSize(">").x;
		size_t start = 0;
		for (size_t slash = path.find('/'); slash != std::string::npos; slash = path.find('/', start))
		{
			const std::string name = path.substr(start, slash - start);
			const float width = separator + ImGui::CalcTextSize(name.c_str()).x + 2 * gap;
			if (ImGui::GetItemRectMax().x + width <= end)
				ImGui::SameLine(0, gap);
			ImGui::TextDisabled(">");
			ImGui::SameLine(0, gap);
			ImGui::TextWrapped("%s", name.c_str());
			start = slash + 1;
		}
		ImGui::EndGroup();
	}

	void ClipProperties(const ResourceAudioClip& clip)
	{
		const Audio::Json& info = clip.settings;
		const double seconds = info.value("seconds", 0.);
		const int rate = info.value("rate", 0);
		const int channels = info.value("channels", 0);
		if (seconds <= 0 || !rate || !channels)
			return;
		Property("Duration", std::format("{:.2f} s", seconds));
		Property("Sample rate", std::format("{} Hz", TokenCount(rate)));
		Property("Channels", std::to_string(channels));
		Property("Decoded", SizeLabel(uint64_t(seconds * channels * rate * 4)));
	}

	void FontProperties(const FontInformation& font)
	{
		Property("Family", font.family);
		Property("Style", font.style);
		Property("Author", font.author);
		if (font.copyright.empty() && font.license.empty() && font.url.empty())
			return;
		PropertyRow("Rights");
		if (ImGui::TreeNodeEx("Font license", ImGuiTreeNodeFlags_NoTreePushOnOpen))
		{
			for (const std::string* field : {&font.copyright, &font.license, &font.url})
			{
				if (!field->empty())
					ImGui::TextWrapped("%s", field->c_str());
			}
		}
	}

	enum class TagAction
	{
		None,
		Search,
		Remove
	};

	TagAction TagButton(const std::string& tag, bool assigned, bool editable, float width, float& used)
	{
		const ImGuiStyle& style = ImGui::GetStyle();
		const float height = ImGui::GetFrameHeight();
		const float gap = style.ItemInnerSpacing.x;
		ImDrawList* draw = ImGui::GetWindowDrawList();
		const ImVec2 text = ImGui::CalcTextSize(tag.c_str());
		const float suffix = editable ? height : style.FramePadding.x;
		const float size = std::min(width, text.x + style.FramePadding.x + gap + suffix);
		if (used > 0 && used + gap + size <= width)
		{
			ImGui::SameLine(0, gap);
			used += gap;
		}
		else
			used = 0;
		used += size;
		ImGui::PushID(tag.c_str());
		const ImVec2 start = ImGui::GetCursorScreenPos();
		const ImVec2 end = start + ImVec2(size, height);
		const float label = editable ? std::max(1.f, size - height) : size;
		const bool clicked = ImGui::InvisibleButton("##searchTag", {label, height}, ImGuiButtonFlags_EnableNav);
		const bool search = ImGui::IsItemHovered();
		if (search)
			ImGui::SetItemTooltip("Search for %s (%s)", tag.c_str(), assigned ? "assigned" : "automatic");
		bool removed = false;
		bool remove = false;
		if (editable)
		{
			ImGui::SameLine(0, 0);
			removed = ImGui::InvisibleButton("##removeTag", {height, height}, ImGuiButtonFlags_EnableNav);
			remove = ImGui::IsItemHovered();
			if (remove)
				ImGui::SetItemTooltip("Remove %s", tag.c_str());
		}
		if (search || remove)
			ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

		const ImGuiCol fill = search || remove ? ImGuiCol_ButtonHovered : ImGuiCol_Button;
		draw->AddRectFilled(start, end, ImGui::GetColorU32(fill), style.FrameRounding);
		const ImGuiCol edge = assigned ? ImGuiCol_TextLink : ImGuiCol_Border;
		draw->AddRect(start, end, ImGui::GetColorU32(edge), style.FrameRounding);
		const ImVec2 pos = start + style.FramePadding;
		const ImVec2 limit = end - ImVec2(suffix, 0);
		ImGui::RenderTextEllipsis(draw, pos, limit, limit.x, tag.c_str(), nullptr, &text);
		if (editable)
		{
			const ImVec2 center = end - ImVec2(height, height) * .5f;
			const ImU32 tint = ImGui::GetColorU32(remove ? ImGuiCol_TextLink : ImGuiCol_TextDisabled);
			const float r = ImGui::GetFontSize() * .19f;
			draw->AddLine(center - ImVec2(r, r), center + ImVec2(r, r), tint, 1.4f);
			draw->AddLine(center - ImVec2(-r, r), center + ImVec2(-r, r), tint, 1.4f);
		}
		ImGui::PopID();
		if (clicked)
			return TagAction::Search;
		if (removed)
			return TagAction::Remove;
		return TagAction::None;
	}
}

void WindowVault::Properties(const Asset& item)
{
	const std::string path = Imported(item);
	const bool changed = !path.empty() && item.metadata.at("imports").value(library->identify(path), "") != item.version;
	const float width = ImGui::GetContentRegionAvail().x;
	const float label = std::min(width * .43f, std::max(width * .26f, ImGui::CalcTextSize("Sample rate").x));
	ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, {6, 4});
	if (ImGui::BeginTable("##vaultProperties", 2, ImGuiTableFlags_BordersInner | ImGuiTableFlags_SizingStretchProp))
	{
		ImGui::TableSetupColumn("Property", ImGuiTableColumnFlags_WidthFixed, label);
		ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch);
		Folder(SourcePath(item.path));
		if (clipEntries.files.contains(item.path))
			Property("Source", Utf8(Native(SourcePath(item.path)).filename()));
		Property("File size", SizeLabel(item.bytes));
		if (mesh)
		{
			if (const Animation::Clip* take = mesh->Current())
			{
				Property("Duration", std::format("{:.2f} s", take->length));
				Property("Tracks", TokenCount(take->tracks.size()));
			}
			if (!mesh->target->model.parts.empty())
				Property("Triangles", TokenCount(mesh->Triangles()));
			if (item.skinned || mesh->Current())
				Property("Bones", TokenCount(mesh->source->model.rig.bones.size()));
		}
		else if (ModelFile(item.name) && !item.details.empty())
			Property("Geometry", item.details);
		else if (!item.details.empty())
			Property("Dimensions", item.details + " px");
		else if (previewSize.x > 0)
			Property("Preview size", std::format("{} x {} px", int(previewSize.x), int(previewSize.y)));
		if (pages > 1)
			Property("Pages", std::to_string(pages));
		if (audioPreview)
			ClipProperties(*audioPreview);
		if (font)
			FontProperties(*font);
		if (library && !discoveries.files.contains(SourcePath(item.path)))
		{
			if (changed)
				Property("Project", "Vault source has changed.");
			else if (!path.empty())
				Property("Project", "Imported");
			else if (CanImport(item))
				Property("Project", "Not imported");
		}
		ImGui::EndTable();
	}
	ImGui::PopStyleVar();

	if (library && !path.empty())
	{
		if (ImGui::Button("Show in Library"))
		{
			try
			{
				library->reveal(path);
			}
			catch (const std::exception& e)
			{
				message = e.what();
			}
		}
		const float licenseWidth = ImGui::CalcTextSize("Open License").x + 2 * ImGui::GetFrameHeight();
		if (!item.licenses.empty() && ImGui::GetItemRectSize().x + licenseWidth <= width)
			ImGui::SameLine();
	}
	LicenseButton(item.licenses);
	if (library && !path.empty())
	{
		if (item.metadata.contains("textureSettings") || item.metadata.contains("audioSettings") ||
			(item.metadata.contains("dependencies") && !item.metadata.at("dependencies").empty()))
		{
			if (ImGui::Button("Restore import settings..."))
				StartSettingsImport(item.path);
		}
		if (changed)
		{
			if (ImGui::Button("Reimport..."))
			{
				StartImport({item.path}, Utf8(Native(path).parent_path()), Utf8(Native(path).filename()));
			}
		}
	}
}

void WindowVault::TagsPanel(const Asset& item)
{
	auto change = [&](const Paths& add, const Paths& remove)
	{
		try
		{
			EditTags(add, remove);
		}
		catch (const std::exception& e)
		{
			message = e.what();
		}
	};
	const size_t count = item.automatic.size() + item.tags.size();
	const std::string title = std::format("Tags  {}###VaultTags", count);
	if (!ImGui::CollapsingHeader(title.c_str(), ImGuiTreeNodeFlags_DefaultOpen))
		return;
	const bool editable = SelectionReady();
	if (editable && selected.size() > 1)
		ImGui::TextWrapped("Apply changes to %zu selected assets", selected.size());
	const float width = ImGui::GetContentRegionAvail().x;
	float used = 0;
	for (const Paths* tags : {&item.automatic, &item.tags})
	{
		for (const std::string& tag : *tags)
		{
			const TagAction action = TagButton(tag, tags == &item.tags, editable, width, used);
			if (action == TagAction::Search)
			{
				filter.search = tag;
				dirty = true;
			}
			else if (action == TagAction::Remove)
				change({}, {tag});
		}
	}
	if (!editable)
	{
		ImGui::PushTextWrapPos(0);
		ImGui::TextDisabled("Tag editing available when indexing finishes");
		ImGui::PopTextWrapPos();
		return;
	}
	ImGui::SetNextItemWidth(-52);
	bool submit = ImGui::InputTextWithHint("##tags", "Comma-separated tags", &tagText, ImGuiInputTextFlags_EnterReturnsTrue);
	ImGui::SameLine();
	if ((ImGui::Button("Add") || submit) && !tagText.empty())
	{
		change(Tags(tagText), {});
		tagText.clear();
	}
	if (!tagText.empty())
	{
		int count = 0;
		for (const std::pair<const std::string, size_t>& suggestion : catalog.Data().vocabulary)
		{
			const std::string& tag = suggestion.first;
			if (!tag.starts_with(LowerCase(tagText)))
				continue;
			if (ImGui::SmallButton(tag.c_str()))
				tagText = tag;
			if (++count == 6)
				break;
		}
		if (ImGui::SmallButton("Remove tags from selection"))
		{
			change({}, Tags(tagText));
			tagText.clear();
		}
	}
}
