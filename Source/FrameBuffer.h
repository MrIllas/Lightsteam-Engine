#pragma once
#include "RenderTarget.h"

class FrameBuffer : public RenderTarget
{
public:
    void CreateBuffer(int width, int height);
    uint64_t GetTextureBuffer() const;
};
