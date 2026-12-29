#pragma once

#include "../../RenderPipeline.h"

// Full-resolution post processing shared by Rasterized and Ray-tracing.
class Forward3D : public RenderPipeline
{
public:
	void PlanPost(const Camera& camera, PostSettings& post, float& exposure, float& preExposure) const override;
	bool SharesGrid() const override { return true; }
	void PreparePost(const Camera& camera, const CameraMapping& view, float frameSeconds, bool lens,
		PostSettings& post, Graphics::CameraFinish& finish) const override;
};
