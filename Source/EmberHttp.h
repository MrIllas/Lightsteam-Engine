#pragma once
#include <functional>
#include <stop_token>
#include <string>
#include <string_view>

namespace Ember
{
    struct Profile;
    std::string validateEndpoint(const Profile& profile);

    // Called on a request worker. An empty body selects GET (model discovery).
    void http(const Profile& profile, const std::string& key, const std::string& path,
        const std::string& body, std::stop_token stop, unsigned& status,
        const std::function<void(std::string_view)>& consume, const std::string& contentType="application/json");
}
