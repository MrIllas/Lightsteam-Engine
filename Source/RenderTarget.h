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
	void Begin(bool empty = false) const;
	void End() const;
	Graphics::Handle GetTexture() const;

private:
	std::array<Graphics::Handle, Graphics::framesInFlight> handles{};
	int width = 0, height = 0;
};
