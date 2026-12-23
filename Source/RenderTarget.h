#pragma once
#include "Graphics.h"
#include <array>

class RenderTarget
{
public:
	RenderTarget() = default;
	RenderTarget(const RenderTarget&) = delete;
	RenderTarget& operator=(const RenderTarget&) = delete;
	~RenderTarget();

	void Resize(int w, int h);
	void Begin(bool empty = false) const
	{
		if (GetTexture()) Graphics::BeginTarget(GetTexture(), empty);
	}
	void End() const
	{
		if (GetTexture()) Graphics::EndTarget();
	}
	Graphics::Handle GetTexture() const { return handles[Graphics::FrameSlot()]; }

private:
	std::array<Graphics::Handle, Graphics::framesInFlight> handles{};
	int width = 0, height = 0;
};
