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
	float pixelScale = 1.f;
	void Prepare(Camera& camera, float2 size, const RenderScene& scene, const std::vector<size_t>& visible) override;
	void Draw(Camera& camera, const RenderScene& scene, const std::vector<size_t>& visible) override;

private:
	void DrawGrid(const Camera& camera);
	void DrawOutline();
	void DrawLines(const RenderItem& item);
	const SceneSettings& settings;
	RenderTarget mask;
	Graphics::Handle quad = 0;
	bool hasMask = false;
};
