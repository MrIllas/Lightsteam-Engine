#define IMGUI_DEFINE_MATH_OPERATORS
#include "LibraryTile.h"
#include "LibraryThumbnails.h"
#include "ProjectCatalog.h"
#include "ResourceMaterial.h"
#include "ResourceMesh.h"
#include "ResourceModel.h"
#include "ResourceTexture.h"
#include "Tools/ImGuiUtilities.h"
#include "ImGui/imgui_internal.h"
#include <algorithm>

namespace
{
	constexpr LibraryTile::Filter filters[] = {{"All Types", "Asset", RESOURCE_TYPE::UNKNOWN},
		{"Materials", "Material", RESOURCE_TYPE::MATERIAL}, {"Textures", "Texture", RESOURCE_TYPE::TEXTURE},
		{"Models", "Model", RESOURCE_TYPE::MODEL}, {"Meshes", "Mesh", RESOURCE_TYPE::MESH}, {"Prefabs", "Prefab", RESOURCE_TYPE::PREFAB},
		{"Scenes", "Scene", RESOURCE_TYPE::SCENE}, {"Scripts", "Script", RESOURCE_TYPE::SCRIPT}, {"Shaders", "Shader", RESOURCE_TYPE::SHADER},
		{"Audio Clips", "Audio Clip", RESOURCE_TYPE::AUDIO_CLIP}, {"Playlists", "Playlist", RESOURCE_TYPE::AUDIO_PLAYLIST},
		{"Animation", "Animation", RESOURCE_TYPE::ANIMATION_DATA}, {"Skyboxes", "Skybox", RESOURCE_TYPE::SKYBOX},
		{"Render Textures", "Render Texture", RESOURCE_TYPE::RENDER_TEXTURE},
		{"Post-Processing Profiles", "Post-Processing Profile", RESOURCE_TYPE::RENDER_PROFILE},
		{"Lighting", "Lighting", RESOURCE_TYPE::LIGHTING}, {"Fonts", "Font", RESOURCE_TYPE::UI_FONT},
		{"UI Styles", "UI Style", RESOURCE_TYPE::UI_STYLE}, {"UI Themes", "UI Theme", RESOURCE_TYPE::UI_THEME},
		{"UI Animations", "UI Animation", RESOURCE_TYPE::UI_ANIMATION}, {"Sprite Atlases", "Sprite Atlas", RESOURCE_TYPE::UI_ATLAS},
		{"Markdown", "Markdown", RESOURCE_TYPE::MARKDOWN}, {"Text", "Text", RESOURCE_TYPE::PLAIN_TEXT},
		{"JSON", "JSON", RESOURCE_TYPE::JSON_DOCUMENT}, {"Other", "Asset", RESOURCE_TYPE::UNKNOWN}};

	bool DrawModel(LibraryThumbnails& thumbnails, const LibraryTile::Asset& asset, ImVec2 pos, float size, bool play)
	{
		if (!asset.resource)
			return false;
		ModelPreviews::Image image;
		ResourceModel* model = dynamic_cast<ResourceModel*>(asset.resource);
		if (model && asset.mesh)
			image = thumbnails.models.Get(*model, *asset.mesh, size);
		else if (model && asset.type == LibraryTile::Type::Clip)
			image = thumbnails.models.Get(*model, asset.clip, size, play);
		else
			image = thumbnails.models.Get(*asset.resource, size, play);
		if (!image.handle)
			return false;
		ImGui::GetWindowDrawList()->AddImage(Graphics::UiTexture(image.handle), pos, pos + ImVec2(size, size), {0, image.flipY ? 1.f : 0.f},
			{1, image.flipY ? 0.f : 1.f}, ImGui::GetColorU32(IM_COL32_WHITE));
		return true;
	}
}

std::span<const LibraryTile::Filter> LibraryTile::Filters()
{
	return filters;
}

const char* LibraryTile::TypeName(RESOURCE_TYPE type)
{
	for (const Filter& filter : filters)
	{
		if (filter.type == type)
			return filter.single;
	}
	return "Asset";
}

LibraryTile::Type LibraryTile::TypeOf(RESOURCE_TYPE type)
{
	switch (type)
	{
		case RESOURCE_TYPE::SCRIPT:
			return Type::Script;

		case RESOURCE_TYPE::ANIMATION_DATA:
		case RESOURCE_TYPE::JSON_DOCUMENT:
			return Type::Json;

		case RESOURCE_TYPE::UI_STYLE:
		case RESOURCE_TYPE::UI_THEME:
		case RESOURCE_TYPE::UI_ANIMATION:
		case RESOURCE_TYPE::UI_ATLAS:
		case RESOURCE_TYPE::PLAIN_TEXT:
			return Type::PlainText;

		case RESOURCE_TYPE::MARKDOWN:
			return Type::Markdown;

		case RESOURCE_TYPE::AUDIO_CLIP:
			return Type::AudioClip;
		case RESOURCE_TYPE::AUDIO_PLAYLIST:
			return Type::Playlist;
		case RESOURCE_TYPE::SKYBOX:
			return Type::Skybox;
		case RESOURCE_TYPE::LIGHTING:
			return Type::Lighting;
		case RESOURCE_TYPE::RENDER_PROFILE:
			return Type::PostProcessingProfile;
		case RESOURCE_TYPE::RENDER_TEXTURE:
			return Type::RenderTexture;
		case RESOURCE_TYPE::MATERIAL:
			return Type::Material;

		case RESOURCE_TYPE::SHADER:
			return Type::Shader;

		case RESOURCE_TYPE::MODEL:
			return Type::Model;

		case RESOURCE_TYPE::MESH:
			return Type::Mesh;

		case RESOURCE_TYPE::TEXTURE:
			return Type::Texture;

		case RESOURCE_TYPE::SCENE:
			return Type::Scene;
		case RESOURCE_TYPE::PREFAB:
			return Type::Prefab;

		default:
			return Type::Unknown;
	}
}

const char* LibraryTile::Icon(Type type)
{
	switch (type)
	{
		case Type::Script:
			return "Library.CSharp";
		case Type::AudioClip:
		case Type::Playlist:
			return "Vault.Music";
		case Type::Skybox:
		case Type::Lighting:
		case Type::PostProcessingProfile:
		case Type::RenderTexture:
		case Type::Material:
			return "Library.Material";
		default:
			return "Library.Default";
	}
}

void LibraryTile::Draw(LibraryThumbnails& thumbnails, const Asset& asset, ImVec2 pos, float previewSize, bool row, bool hovered)
{
	ImDrawList& draw = *ImGui::GetWindowDrawList();
	const ImU32 color = ImGui::GetColorU32(ImGuiCol_Text);
	// The vector icons share the original 60 x 60 design coordinates.
	const float unit = previewSize / 60.f;
	const float stroke = std::max(1.f, 2 * unit);
	const auto point = [&](float x, float y)
	{
		return pos + ImVec2(x, y) * unit;
	};
	if (asset.type == Type::Folder)
	{
		draw.AddRectFilled(point(3, 10), point(26, 25), color, 4 * unit);
		draw.AddTriangleFilled(point(22, 10), point(34, 20), point(22, 20), color);
		draw.AddRectFilled(point(3, 17), point(57, 51), color, 4 * unit);
		return;
	}
	// Rows are too small to follow a take.
	if (DrawModel(thumbnails, asset, pos, previewSize, hovered && !row))
		return;
	if (asset.type == Type::Clip)
	{
		draw.AddRect(point(4, 9), point(56, 51), color, 5 * unit, stroke);
		draw.AddTriangleFilled(point(23, 19), point(41, 30), point(23, 41), color);
		return;
	}
	if (asset.type == Type::Model || asset.type == Type::Mesh || asset.type == Type::Prefab)
	{
		const ImU32 line = asset.type == Type::Prefab ? ImGui::GetColorU32(ImGuiCol_TextLink) : color;
		const ImVec2 corners[] = {point(30, 4), point(53, 16), point(53, 43), point(30, 56), point(7, 43), point(7, 16)};
		for (int i = 0; i < 6; ++i)
		{
			draw.AddLine(corners[i], corners[(i + 1) % 6], line, stroke);
		}
		for (int i : {1, 3, 5})
		{
			draw.AddLine(point(30, 29), corners[i], line, stroke);
		}
		return;
	}
	if (asset.type == Type::Json)
	{
		for (float side : {-1.f, 1.f})
		{
			const float x = 30 + side * 14;
			draw.AddBezierCubic(point(30 + side * 6, 6), point(x, 6), point(x, 10), point(x, 18), color, stroke);
			draw.AddBezierCubic(point(x, 18), point(x, 26), point(x, 30), point(30 + side * 23, 30), color, stroke);
			draw.AddBezierCubic(point(30 + side * 23, 30), point(x, 30), point(x, 34), point(x, 42), color, stroke);
			draw.AddBezierCubic(point(x, 42), point(x, 50), point(x, 54), point(30 + side * 6, 54), color, stroke);
		}
		return;
	}
	if (asset.type == Type::PlainText)
	{
		draw.AddRect(point(10, 4), point(50, 56), color, 3 * unit, stroke);
		for (float y : {15.f, 25.f, 35.f, 45.f})
		{
			draw.AddLine(point(17, y), point(y == 45 ? 33.f : 43.f, y), color, stroke);
		}
		return;
	}
	if (asset.type == Type::Markdown)
	{
		draw.AddRect(point(3, 10), point(57, 50), color, 4 * unit, stroke);
		const ImVec2 m[] = {point(12, 40), point(12, 20), point(21, 31), point(30, 20), point(30, 40)};
		draw.AddPolyline(m, 5, color, 2 * stroke, 0);
		draw.AddLine(point(43, 20), point(43, 34), color, 2 * stroke);
		draw.AddTriangleFilled(point(36, 32), point(50, 32), point(43, 41), color);
		return;
	}
	if (asset.type == Type::Shader)
	{
		draw.AddRect(point(4, 9), point(56, 51), color, 5 * unit, stroke);
		draw.AddLine(point(4, 18), point(56, 18), color, stroke);
		draw.AddLine(point(22, 27), point(14, 34), color, stroke);
		draw.AddLine(point(14, 34), point(22, 41), color, stroke);
		draw.AddLine(point(34, 25), point(26, 43), color, stroke);
		draw.AddLine(point(38, 27), point(46, 34), color, stroke);
		draw.AddLine(point(46, 34), point(38, 41), color, stroke);
		return;
	}
	if (asset.type == Type::Scene)
	{
		const ScenePreviews::Image preview = thumbnails.scenes.Project(asset.path);
		if (preview.handle)
		{
			const float scale = previewSize / (std::max)(preview.width, preview.height);
			const ImVec2 size{preview.width * scale, preview.height * scale};
			const ImVec2 start = pos + (ImVec2(previewSize, previewSize) - size) * .5f;
			draw.AddImageRounded(Graphics::UiTexture(preview.handle), start, start + size, {0, 1}, {1, 0}, IM_COL32_WHITE, 3 * unit);
			return;
		}
		draw.AddRect(point(4, 9), point(56, 51), color, 5 * unit, stroke);
		draw.AddCircleFilled(point(41, 22), 6 * unit, color);
		draw.AddTriangleFilled(point(8, 46), point(23, 24), point(38, 46), color);
		draw.AddTriangleFilled(point(25, 46), point(40, 32), point(52, 46), color);
		return;
	}

	if (FontPreview::Supports(asset.path) && thumbnails.fonts.Tile(Projects::FromUtf8(asset.path), pos, previewSize, row))
		return;

	LibraryThumbnails::Preview image;
	if (asset.type == Type::Material)
	{
		if (ResourceMaterial* material = dynamic_cast<ResourceMaterial*>(asset.resource))
		{
			image = thumbnails.Get(*material, previewSize);
		}
	}
	else if (asset.type == Type::Texture)
	{
		if (ResourceTexture* texture = dynamic_cast<ResourceTexture*>(asset.resource))
		{
			image = thumbnails.Get(*texture, previewSize);
		}
	}
	if (image.handle)
	{
		const float scale = previewSize / std::max(image.width, image.height);
		const ImVec2 size{image.width * scale, image.height * scale};
		const ImVec2 start = pos + (ImVec2(previewSize, previewSize) - size) * .5f;
		draw.AddImageRounded(Graphics::UiTexture(image.handle), start, start + size, {0, image.flipY ? 1.f : 0.f}, {1, image.flipY ? 0.f : 1.f},
			ImGui::GetColorU32(IM_COL32_WHITE), 3);
		return;
	}

	const ImTextureID icon = ImGui::GetLabelIcon(Icon(asset.type));
	if (icon)
		draw.AddImage(icon, pos, pos + ImVec2(previewSize, previewSize), {0, 0}, {1, 1}, color);
	else
		draw.AddRect(point(8, 4), point(52, 56), color, 3 * unit, stroke);
}
