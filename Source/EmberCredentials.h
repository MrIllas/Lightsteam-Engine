#pragma once
#include <string>

namespace Ember
{
    struct Profile;
    struct Secret
    {
        Secret() = default;
        Secret(const Secret&) = delete;
        Secret& operator=(const Secret&) = delete;
        ~Secret();
        void read(const Profile& profile);
        std::string value;
    };
}
