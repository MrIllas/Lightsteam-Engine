#pragma once

#include "Renderer.h"
#include "RenderTarget.h"
#include "SceneSettings.h"
#include "VisualPick.h"

class SceneDisplay final : public RenderOverlay
{
public:
	explicit SceneDisplay(const SceneSettings& settings);
	~SceneDisplay() override;
	VisualPick picking;
	void Prepare(Camera& camera, float2 size, const RenderScene& scene, const std::vector<size_t>& visible) override;
	void Draw(Camera& camera, const RenderScene& scene, const std::vector<size_t>& visible) override;
	// The 3D views of editor windows draw the same grid. The caller owns the quad.
	static Graphics::Handle CreateQuad();
	static void DrawGrid(const Camera& camera, const SceneGrid& grid, Graphics::Handle quad);

private:
	void DrawOutline();
	void DrawLines(const RenderItem& item);
	const SceneSettings& settings;
	RenderTarget mask;
	Graphics::Handle quad = 0;
	bool hasMask = false;
};
