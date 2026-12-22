#pragma once
#include "Ember.h"
#include "EmberWindows.h"
#include <functional>

namespace Ember
{
    using Json = nlohmann::json;
    struct Picture;
    struct Conversation;

    // Editor-authored diagnostics only. Never include argument values or exception text.
    struct EditorIssue : std::runtime_error
    {
        using std::runtime_error::runtime_error;
    };

    struct CompilerIssue : EditorIssue
    {
        using EditorIssue::EditorIssue;
    };

    struct Step
    {
        std::string action;
        Json args;
        Permissions needs = 0;
        std::string approval;
        std::string result;
        enum State { Pending, Waiting, Approved, Done, Failed, Skipped } state = Pending;
        std::optional<size_t> observed;
        std::string waitingFor;
        bool started = false;
        int actor = 0;
        std::string importStage;
        std::string rule, protection, destination, reviewDetails, decision;
        bool allowTask = false, remember = false, invalidJson = false;
        uint64_t captureId = 0;
        std::optional<size_t> inputRevision;
        bool compilationFailed = false;
        std::string objective;
    };

    // Bound only by the editor. Providers supply arguments, never callbacks or permission bits.
    struct Executor
    {
        std::function<Json(const Step&)> execute;
        std::function<std::string(const Step&)> review;
        std::function<bool(const Step&)> ready;
        std::function<bool(int,Step&,Permissions,Picture&)> capture;
        std::function<void(int)> cancelCapture;
        std::function<bool()> playing;
        std::function<void(int)> snapshot;
        std::function<bool(int,Step&)> prepare;
        std::function<bool(int,Step&,Json&)> background;
        std::function<void(int)> cancelWork;
        std::function<Json(int)> simulation;
        std::function<std::pair<uint64_t,std::string>()> scene;
        std::function<void(const Conversation&,const Step&,bool)> record;
        std::function<void(int)> forget;
        std::function<void(Conversation&,Step&,const Json*)> ownership;
        std::function<std::optional<size_t>(const Step&)> revision;
    };

    struct Plan
    {
        Permissions required = 0, once = 0, blocked = 0;
        std::vector<Step> steps;
        size_t next = 0;
        bool followUp = false;
        bool dismissed = false;
        int failures = 0;
        std::string lastFailure;
        bool pending() const { return next < steps.size(); }
    };

    Permissions preflight(std::string_view prompt);
    bool screenshotPrompt(std::string_view prompt,Plan& plan,bool playing=false);
    bool requestsScreenshot(std::string_view prompt);
    bool requiresVision(std::string_view prompt);
    bool sensitiveText(std::string_view text);
    std::string accessSummary(Permissions required, Permissions allowed);
    const Json& requireField(const Json& object,const char* key,std::string_view type,const std::string& path);
    Tool planTool();
    void appendPlan(Plan& plan, const std::vector<ToolCall>& calls);
}
