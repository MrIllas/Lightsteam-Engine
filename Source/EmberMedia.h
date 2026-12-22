#pragma once
#include "EmberVault.h"
#include <array>

namespace Ember
{
    struct Picture
    {
        int width=0, height=0;
        std::vector<unsigned char> rgba;
        std::string png() const;
        void copy() const;
    };
    Picture decode(const std::string& data,int limit=4096);
    Picture picture(const fs::path& path,int limit=4096);
    Picture clipboard();
    Picture fileIcon(const std::string& filename);
    Picture pdfPage(const fs::path& path,int page,int& pages);
    struct MeshPreview
    {
        struct Point { float x,y,z; };
        std::vector<std::array<Point,3>> triangles;
        explicit MeshPreview(const fs::path& path);
        Picture render(int size,float yaw=.55f,float pitch=.34f) const;
    };
    struct MediaPlayer
    {
        void* window=nullptr;
        void* player=nullptr;
        void play(const fs::path& source);
        void stop();
        ~MediaPlayer() { stop(); }
    };
}
