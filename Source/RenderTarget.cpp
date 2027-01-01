#include "RenderTarget.h"

RenderTarget::~RenderTarget()
{
	for (unsigned int h : handles)
	{
		Graphics::Destroy(h);
	}
}

void RenderTarget::Resize(int w, int h)
{
	if (w < 1 || h < 1)
		return;
	if (w == width && h == height)
		return;
	// Each in-flight frame can sample and render its own camera images.
	std::array<Graphics::Handle, Graphics::framesInFlight> replacements{};
	try
	{
		for (unsigned int& target : replacements)
		{
			target = Graphics::CreateTarget(w, h);
		}
	}
	catch (...)
	{
		for (unsigned int handle : replacements)
		{
			Graphics::Destroy(handle);
		}
		throw;
	}
	handles.swap(replacements);
	for (unsigned int handle : replacements)
	{
		Graphics::Destroy(handle);
	}
	width = w;
	height = h;
}

void RenderTarget::Begin(bool empty) const
{
	if (GetTexture())
		Graphics::BeginTarget(GetTexture(), empty);
}

void RenderTarget::End() const
{
	if (GetTexture())
		Graphics::EndTarget();
}

Graphics::Handle RenderTarget::GetTexture() const
{
	return handles[Graphics::FrameSlot()];
}
