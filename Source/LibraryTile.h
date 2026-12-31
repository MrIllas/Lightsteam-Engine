#pragma once

#include "Resource.h"
#include <ImGui/imgui.h>
#include <span>
#include <string>

class LibraryThumbnails;
class ResourceMesh;

// Draws the picture or icon of an asset, the same in the Library and the object picker.
class LibraryTile
{
public:
	enum class Type
	{
		Background,
		Folder,
		Script,
		Markdown,
		Style,
		Theme,
		Animation,
		Atlas,
		AudioClip,
		Playlist,
		PlainText,
		Json,
		Skybox,
		PostProcessingProfile,
		Lighting,
		RenderTexture,
		Material,
		Shader,
		ShaderInclude,
		Model,
		Mesh,
		Clip,
		Texture,
		Scene,
		Prefab,
		Unknown
	};

	struct Asset
	{
		Type type = Type::Unknown;
		std::string path;
		Resource* resource = nullptr;
		ResourceMesh* mesh = nullptr; // A mesh inside the model.
		std::string clip; // A take inside the model.
	};

	// The choices of a type menu. The first one shows every type.
	struct Filter
	{
		const char* name;
		const char* single;
		RESOURCE_TYPE type;
	};

	static std::span<const Filter> Filters();
	static const char* TypeName(RESOURCE_TYPE type);
	static Type TypeOf(RESOURCE_TYPE type);
	static const char* Icon(Type type);
	// A hovered tile plays its take, unless it is a row of a list.
	static void Draw(LibraryThumbnails& thumbnails, const Asset& asset, ImVec2 position, float previewSize, bool row, bool hovered);
};
