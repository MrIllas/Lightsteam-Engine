#pragma once

#include "AddMenu.h"
#include "Tools/NlohmannUtilities.h"
#include <string>
#include <utility>
#include <vector>

class CameraAsset;
class MaterialEditor;

// Edits the effects of a post-processing asset. The Post-Processing window and the Inspector draw it.
class PostProcessingEditor
{
public:
	// The asset is stored after an edit. The caller stores finished edits of the materials.
	void Draw(CameraAsset& asset, MaterialEditor& materials, float& column);

private:
	using Json = nlohmann::ordered_json;

	AddMenu::Entries Addable(Json& data) const;
	void BuiltIn(Json& effects, float& column);
	void Materials(Json& entries, MaterialEditor& materials, float& column);

	AddMenu addMenu;
	// The full-screen materials of the project by ID and name, read when the menu opens.
	std::vector<std::pair<std::string, std::string>> available;
	// A material of the asset that gets its own copy after the interface is drawn.
	std::string duplicate;
};
