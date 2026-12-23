#include "RenderTarget.h"

RenderTarget::~RenderTarget()
{
	for (auto h : handles)
	{
		Graphics::Destroy(h);
	}
}

void RenderTarget::Resize(int w, int h)
{
	if (w < 1 || h < 1) return;
	if (w == width && h == height) return;
	// Each in-flight frame can sample and render its own camera images.
	std::array<Graphics::Handle, Graphics::framesInFlight> replacements{};
	try
	{
		for (auto& target : replacements)
		{
			target = Graphics::CreateTarget(w, h);
		}
	}
	catch (...)
	{
		for (auto handle : replacements)
		{
			Graphics::Destroy(handle);
		}
		throw;
	}
	handles.swap(replacements);
	for (auto handle : replacements)
	{
		Graphics::Destroy(handle);
	}
	width = w;
	height = h;
}
