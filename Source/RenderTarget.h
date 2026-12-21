#pragma once
#include "Graphics.h"
#include <array>

class RenderTarget {
public:
    RenderTarget() = default;
    RenderTarget(const RenderTarget&) = delete;
    RenderTarget& operator=(const RenderTarget&) = delete;
    ~RenderTarget() { for (auto h : handles) Graphics::destroy(h); }

    void resize(int w, int h)
    {
        if (w < 1 || h < 1) return;
        if (w == width && h == height) return;
        // Each in-flight frame can sample and render its own camera images.
        std::array<Graphics::Handle, Graphics::framesInFlight> replacements{};
        try {
            for (auto& target : replacements) target = Graphics::createTarget(w, h);
        } catch (...) {
            for (auto handle : replacements) Graphics::destroy(handle);
            throw;
        }
        handles.swap(replacements);
        for (auto handle : replacements) Graphics::destroy(handle);
        width = w;
        height = h;
    }
    void begin(bool empty = false) const { if (texture()) Graphics::beginTarget(texture(), empty); }
    void end() const { if (texture()) Graphics::endTarget(); }
    Graphics::Handle texture() const { return handles[Graphics::frameSlot()]; }

private:
    std::array<Graphics::Handle, Graphics::framesInFlight> handles{};
    int width = 0, height = 0;
};
