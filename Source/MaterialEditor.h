#pragma once
#include <string>

class ComponentMeshRenderer;
class Material;
class ResourceMaterial;
struct ShaderProperty;

// Draws the material part of a mesh renderer. Edits apply at once.
// The asset is written when the user finishes an edit, so Undo sees one change.
class MaterialEditor
{
public:
	void Draw(ComponentMeshRenderer& renderer);
	// Call every frame, even when no material is visible.
	void StoreFinishedEdit();

private:
	void DrawSelector(ComponentMeshRenderer& renderer);
	bool DrawShader(Material& material);
	bool DrawProperty(Material& material, const ShaderProperty& property);
	bool DrawTexture(Material& material, const ShaderProperty& property);
	bool DrawRenderState(Material& material);

	std::string edited;
};
