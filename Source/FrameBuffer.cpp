#include "FrameBuffer.h"

void FrameBuffer::CreateBuffer(int width, int height)
{
	Resize(width, height);
}

uint64_t FrameBuffer::GetTextureBuffer() const
{
	return Graphics::UiTexture(GetTexture());
}
