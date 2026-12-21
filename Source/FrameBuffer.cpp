#include "FrameBuffer.h"

void FrameBuffer::CreateBuffer(int width, int height)
{
    resize(width, height);
}

uint64_t FrameBuffer::GetTextureBuffer() const
{
    return Graphics::uiTexture(texture());
}
