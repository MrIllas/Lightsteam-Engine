#pragma once
#include "Tools/NlohmannUtilities.h"
#include <string>
#include <memory>
#include <map>
#include <vector>

class ComponentMeshRenderer;
class Material;
class MaterialSlot;
class ResourceMaterial;
struct ShaderProperty;
namespace Inspector
{
	struct Objects;
	struct Section;
}

// Draws the material part of a mesh renderer. Edits apply at once.
// The asset is written when the user finishes an edit, so Undo sees one change.
class MaterialEditor
{
public:
	// Writes a copy next to the original, or to Assets when the original belongs to a read-only package.
	static ResourceMaterial& Duplicate(ResourceMaterial* asset, const Material& source, unsigned requiredAccess = 0);
	static ResourceMaterial& MakeUnique(MaterialSlot& renderer, const Material& source, unsigned requiredAccess = 0);
	static void ApplySnapshot(MaterialSlot& renderer, nlohmann::ordered_json saved);
	void Draw(const std::vector<ComponentMeshRenderer*>& renderers, bool playing, const std::string& filter, float& column,
		Inspector::Objects* view = nullptr, const Inspector::Section* part = nullptr);
	void DrawSlots(const std::vector<MaterialSlot*>& slots, bool playing, const std::string& filter, float& column,
		ComponentMeshRenderer* mesh = nullptr, Inspector::Objects* view = nullptr, const Inspector::Section* part = nullptr);
	void Assets(const std::vector<ResourceMaterial*>& assets, const std::string& filter, float& column, Inspector::Objects* view = nullptr,
		const Inspector::Section* part = nullptr);
	// Call every frame, even when no material is visible.
	void StoreFinishedEdit();

private:
	void DrawOverrides(ComponentMeshRenderer& renderer, float& column);
	bool Properties(const std::vector<std::shared_ptr<Material>>& targets, const std::string& filter, float& column, Inspector::Objects* view,
		const Inspector::Section* part);
	bool DrawShader(Material& material);
	bool DrawProperty(Material& material, const ShaderProperty& property, bool mixed = false);
	bool DrawTexture(Material& material, const ShaderProperty& property, bool mixed);
	bool DrawRenderState(
		Material& material, float& column, const std::string& filter, Inspector::Objects* view, const Inspector::Section* part);

	void Store();

	std::map<std::string, std::shared_ptr<Material>> edited;
};
