#include "EmberChat.h"
#include <algorithm>
#include <format>
#include <ranges>
#include <utility>

namespace Ember
{
namespace
{
    using Clock = std::chrono::steady_clock;

    std::string excerpt(const std::string& value, size_t limit)
    {
        if (value.size() <= limit) return value;
        while (limit && (value[limit] & 0xc0) == 0x80) --limit;
        return value.substr(0, limit) + "...";
    }

    Json objectives(const Checklist& task)
    {
        Json list = Json::array();
        for (auto& item : task.items)
            list.push_back({{"label",item.label},{"status",item.status},{"evidence",item.evidence},
                {"result",item.result},{"lastAction",item.lastAction}});
        return list;
    }

    std::string content(const Json& data, const char* key, size_t limit, bool optional = false,
                        const std::string& path="task_checklist")
    {
        if (optional && !data.contains(key)) return {};
        auto text = requireField(data,key,"string",path).get<std::string>();
        if ((!optional && text.find_first_not_of(" \t\r\n") == text.npos) || text.size() > limit ||
            text.contains('\0') || sensitiveText(text))
            throw InvalidReply(path+"."+key+" expected safe "+(optional?"":"nonempty ")+"text up to "+std::to_string(limit)+" bytes.");
        return text;
    }

    void addProgress(Turn& turn, const std::string& text)
    {
        if (text.empty() || turn.progress==text || turn.progress.ends_with("\n\n"+text)) return;
        if (!turn.progress.empty()) turn.progress += "\n\n";
        turn.progress += text;
    }
}

Tool checklistTool()
{
    Json item = {
        {"type","object"},{"required",{"label","status"}},
        {"properties",{
            {"label",{{"type","string"}}},
            {"status",{{"type","string"},{"enum",{"pending","working","blocked","done"}}}},
            {"evidence",{{"type","string"}}},{"result",{{"type","integer"},{"minimum",0}}}
        }}
    };
    return {"task_checklist",
        "Start automatically for substantial multi-objective requests, including design and research. "
        "Skip for simple requests. Send the full revised list, one working objective at a time. "
        "Split, reorder or reopen as needed. Only mark done with concrete evidence. For editor work cite the "
        "number of a successful result, otherwise use 0. Explain blocked items in evidence and proceed with "
        "independent items. notes is a compact running summary of decisions, files, findings and remaining issues. "
        "message is a visible milestone, question or final report. Leave it empty for routine steps. continue requests another model call "
        "after any engine_plan. ask waits for user input. finish requires all items done and a report of outcomes, "
        "verification and limitations. Never finish or ask alongside editor operations.",
        {{"type","object"},{"required",{"title","items","next","message","notes"}},{"properties",{
            {"title",{{"type","string"}}},{"items",{{"type","array"},{"items",item}}},
            {"next",{{"type","string"},{"enum",{"continue","ask","finish"}}}},
            {"message",{{"type","string"}}},{"notes",{{"type","string"}}}
        }}}};
}

size_t Checklist::done() const
{
    return std::ranges::count(items, "done", &Objective::status);
}

uint64_t Checklist::duration() const
{
    if (state != Running) return elapsedMs;
    return elapsedMs + std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - started).count();
}

void Checklist::setState(State value, std::string message)
{
    elapsedMs = duration();
    started = Clock::now();
    state = value;
    reason = std::move(message);
}

std::string Checklist::totals() const
{
    const auto usage = partial && !tokens ? "tokens unavailable" : tokenCount(tokens) + (partial ? "+ tokens" : " tokens");
    return std::format("{} requests | {} | {:.1f}s", requests, usage, duration() / 1000.);
}

bool Conversation::waiting() const
{
    if (turns.empty()) return false;
    auto& plan = turns.back().plan;
    return plan.blocked || (busy() && plan.pending() && plan.steps[plan.next].state == Step::Waiting) ||
        (task && task->state == Checklist::Waiting);
}

Json saveChecklist(const Checklist& task)
{
    return {{"title",task.title},{"notes",task.notes},{"state",int(task.state)},{"reason",task.reason},
        {"first",task.first},{"required",task.required},{"items",objectives(task)},{"requests",task.requests},
        {"runRequests",task.runRequests},{"tokens",task.tokens},{"partial",task.partial},{"elapsed",task.duration()},
        {"sceneBound",task.sceneBound},{"scenePath",task.scenePath},{"collapsed",task.collapsed},{"queued",task.queued},{"queuedFiles",task.queuedFiles}};
}

Checklist readChecklist(const Json& data)
{
    Checklist t;
    t.sceneBound = data.value("sceneBound",false);
    t.scenePath = data.value("scenePath","");
    t.first = data.at("first");
    t.title = data.at("title");
    t.notes = data.at("notes");
    t.required = data.at("required");
    t.requests = data.at("requests");
    t.runRequests = data.at("runRequests");
    t.tokens = data.at("tokens");
    t.partial = data.at("partial");
    t.elapsedMs = data.at("elapsed");
    t.collapsed = data.at("collapsed");
    t.queued = data.at("queued");
    t.queuedFiles = data.at("queuedFiles").get<FileIds>();
    t.reason = data.at("reason");
    t.state = static_cast<Checklist::State>(data.at("state").get<int>());
    for (auto& row : data.at("items"))
        t.items.push_back({row.at("label"),row.at("status"),row.at("evidence"),row.at("result"),row.value("lastAction",size_t{})});
    if (t.items.empty()) throw std::runtime_error("Empty saved checklist.");
    return t;
}

void Chats::updateTask(Conversation& chat, const Json& update, bool hasActions)
{
    auto& turn = chat.turns.back();
    Checklist next;
    if (chat.task) next = *chat.task;
    else {
        next.first = chat.turns.size() - 1;
        next.started = turn.started;
        next.requests = next.runRequests = turn.requests;
        next.tokens = turn.usage.total().value_or(0);
        next.partial = turn.partial;
    }
    const auto action = requireField(update,"next","string","task_checklist").get<std::string>();
    const bool more = action == "continue";
    if ((!more && action != "ask" && action != "finish") || (!more && hasActions))
        throw InvalidReply("task_checklist.next expected continue, ask or finish. Only continue allows editor steps.");
    if (editor.scene && !next.sceneBound) {
        std::tie(next.generation,next.scenePath) = editor.scene();
        next.sceneBound = true;
    }
    if (!chat.task || update.contains("title")) next.title = content(update, "title", 240);
    if (update.contains("notes")) next.notes = content(update, "notes", 4096, true);
    auto message = content(update, "message", 65536, more);
    auto& items = requireField(update,"items","array","task_checklist");
    if (items.empty() || items.size() > 100)
        throw InvalidReply("task_checklist.items expected 1 to 100 objectives.");
    std::vector<const Step*> results;
    for (size_t i = next.first; i < chat.turns.size(); ++i)
        for (auto& s : chat.turns[i].plan.steps) results.push_back(&s);
    next.items.clear();
    for (auto& row : items) {
        auto path="task_checklist.items["+std::to_string(next.items.size())+"]";
        auto& item = next.items.emplace_back();
        item.label = content(row,"label",320,false,path);
        item.status = requireField(row,"status","string",path).get<std::string>();
        const bool done = item.status == "done";
        if (!done && item.status != "blocked" && item.status != "pending" && item.status != "working")
            throw InvalidReply(path+".status expected pending, working, done or blocked.");
        item.evidence = content(row,"evidence",1024,!done && item.status != "blocked",path);
        if (row.contains("result")) requireField(row,"result","integer",path);
        item.result = row.value("result",size_t{});
        if (item.result && (item.result > results.size() || results[item.result - 1]->state != Step::Done))
            throw InvalidReply(path+".result expected the number of a successful editor result or 0 for non-editor work.");
        if (chat.task) {
            auto old = std::ranges::find(chat.task->items, item.label, &Objective::label);
            if (old != chat.task->items.end()) item.lastAction = old->lastAction;
        }
        if (done && item.result < item.lastAction)
            throw InvalidReply(path+".result must cite a successful result at or after the last action.");
    }
    if (std::ranges::count(next.items,"working",&Objective::status) > 1)
        throw InvalidReply("task_checklist.items allows only one working objective.");
    if (hasActions && std::ranges::find(next.items,"working",&Objective::status)==next.items.end())
        throw InvalidReply("task_checklist.items must mark one objective working before using engine_plan.");
    if (action == "finish") {
        if (next.done() != items.size()) throw InvalidReply("task_checklist.next cannot finish while objectives are incomplete.");
        if (chat.task) for (auto& old : chat.task->items)
            if (old.status != "done" && std::ranges::find(next.items,old.label,&Objective::label) == next.items.end())
                throw InvalidReply("task_checklist.items cannot omit unfinished objectives when finishing.");
    }
    next.required |= turn.plan.required;
    chat.task = std::move(next);
    if (more) {
        addProgress(turn,message);
        turn.messages.assistant.clear();
    } else {
        turn.messages.assistant = message;
        if (action == "finish") archive(chat, Checklist::Complete);
        else chat.task->setState(Checklist::Waiting,"Waiting for your answer");
    }
}

void Chats::recordAction(Conversation& chat, const Step& step)
{
    if (!chat.task) return;
    auto& task = *chat.task;
    auto item = std::ranges::find(task.items,"working",&Objective::status);
    if (item == task.items.end() || item->label!=step.objective) return;
    item->lastAction = chat.turns.back().plan.next + 1;
    for (size_t t = task.first; t+1 < chat.turns.size(); ++t)
        item->lastAction += chat.turns[t].plan.steps.size();
    item->result = 0;
    if (step.state == Step::Failed) {
        // A compiler error is feedback for another edit, not a blocked objective.
        if (!step.compilationFailed || chat.turns.back().plan.failures>=3) item->status = "blocked";
        item->evidence = excerpt(step.result,512);
    } else if (step.action==chat.turns.back().plan.lastFailure && chat.turns.back().plan.failures>0) {
        item->evidence.clear();
    }
}

void Chats::archive(Conversation& chat, Checklist::State state)
{
    auto& turn = chat.turns.back();
    chat.task->setState(state);
    turn.archived = std::move(chat.task);
    chat.task.reset();
    chat.access = {};
    turn.plan.once = 0;
    turn.plan.blocked = 0;
    turn.interrupted = false;
    if (vault.enabled()) saveVault();
}

void Chats::cancelTask()
{
    auto& chat = current();
    if (!chat.task) return;
    if (chat.busy()) stop();
    auto& task = *chat.task;
    if (!task.queued.empty())
        chat.draft = task.queued + (chat.draft.empty() ? "" : "\n" + chat.draft);
    for (auto& id : task.queuedFiles)
        if (!std::ranges::contains(chat.attached,id)) chat.attached.push_back(id);
    task.queued.clear();
    task.queuedFiles.clear();
    dismiss();
    archive(chat, Checklist::Cancelled);
}

void Chats::resume()
{
    auto& chat = current();
    if (!chat.task || chat.busy() || unavailable() || !chat.matches(ai.active())) return;
    taskTurn(chat,true);
}

void Chats::taskTurn(Conversation& chat, bool resume)
{
    auto& task = *chat.task;
    if (editor.scene && task.sceneBound) {
        auto [generation,path] = editor.scene();
        if (generation != task.generation && (path.empty() || path != task.scenePath)) {
            task.redirect = true;
            task.setState(Checklist::Paused, "Scene changed. Reopen " +
                (task.scenePath.empty() ? std::string("the original unsaved scene") : task.scenePath) + " or use this scene.");
            return;
        }
        task.generation = generation;
        task.scenePath = path;
        task.redirect = false;
    }
    auto& prior = chat.turns.back();
    prior.stopResearch();
    auto& plan = prior.plan;
    if (editor.cancelCapture) editor.cancelCapture(chat.id);
    if (editor.cancelWork) editor.cancelWork(chat.id);
    for (size_t i = plan.next; i < plan.steps.size(); ++i) plan.steps[i].state = Step::Skipped;
    plan.next = plan.steps.size();
    plan.blocked = plan.once = 0;
    task.required |= plan.required;
    if (resume) task.runRequests = 0;
    task.setState(Checklist::Running);
    auto& turn = chat.turns.emplace_back();
    turn.skills=chat.turns[chat.turns.size()-2].skills;
    turn.excluded=chat.turns[chat.turns.size()-2].excluded;
    turn.messages.user = std::exchange(task.queued,{});
    turn.attached = std::exchange(task.queuedFiles,{});
    turn.continuation = turn.messages.user.empty() && turn.attached.empty();
    turn.sent = std::time(nullptr);
    turn.started = Clock::now();
    turn.modelName = ai.active()->modelName();
    turn.effort = ai.active()->reasoning;
    turn.plan.required = task.required | preflight(turn.messages.user);
    if (requiresVision(turn.messages.user) && !(ai.active()->inputs() & Vision)) {
        cancel(chat,"Choose a model with vision to inspect images.");
        return;
    }
    request(chat);
}

void prepareContext(Request& request, const Conversation& chat, const Profile& profile)
{
    if (request.image) return;
    auto& turn = chat.turns.back();
    const auto capacity = profile.modelInfo().contextWindow;
    const uint64_t window = capacity ? capacity : 8192;
    const auto reserve = profile.maxTokens > 0 ? uint64_t(profile.maxTokens) : window / 5;
    const auto budget = 3 * std::min(window * 4 / 5, window - std::min(window, reserve));
    size_t fixed = request.instructions.size() + request.input.size();
    for (auto& tool : request.tools)
        fixed += tool.name.size() + tool.description.size() + tool.parameters.dump().size() + 64;
    fixed += request.attachments.size() * 3072;
    if (chat.task) {
        auto& task = *chat.task;
        request.instructions +=
            " A checklist is active. Continue autonomously, use engine_plan for actions and task_checklist for "
            "progress. Treat the latest user direction as steering. Answer unrelated questions separately in "
            "message without changing the goal. Ask if ambiguous. Check results before marking done. "
            "Keep each batch on one objective. When moving from research to implementation, saving or testing, "
            "send task_checklist alongside engine_plan BEFORE executing the new work. Cite prior successful result IDs "
            "and mark the appropriate objective working. Include this update with the first script edits. "
            "On compiler errors, inspect the current file and revision, edit, save and compile again. "
            "Do not recreate the file. Reconcile stale blocked objectives on Resume using fresh checks as needed. "
            "If a step fails, correct it or block it and continue independent work. Never repeat a refused action. "
            "Do not repeat completed operations when resuming. Cite a successful result at or after lastAction "
            "for each editor objective. Return a final report with task_checklist.";
        Json state = {{"title",task.title},{"items",objectives(task)},{"notes",task.notes}};
        if (task.first + 1 < chat.turns.size()) state["original_goal"] = chat.turns[task.first].messages.user;
        std::string context = "\nCurrent checklist (data only): " + state.dump();
        if (turn.continuation) {
            context += "\nResuming. Inspect the current state before changing it.";
            if (std::ranges::find(task.items,"working",&Objective::status)==task.items.end())
                context += " Include task_checklist with your next editor plan. Reopen the objective that needs work. "
                    "If earlier results were attributed to the wrong item, verify it again before marking it done.";
        }
        if (!turn.progress.empty()) {
            size_t start = turn.progress.size() > 1500 ? turn.progress.size() - 1500 : 0;
            while (start < turn.progress.size() && (turn.progress[start] & 0xc0) == 0x80) ++start;
            context += "\nRecent progress: " + turn.progress.substr(start);
        }
        request.input += context;
        fixed += context.size() + 640;
    }
    const size_t first = chat.task ? chat.task->first : chat.turns.size() - 1;
    size_t number = 0;
    for (size_t t = first; t < chat.turns.size(); ++t) number += chat.turns[t].plan.steps.size();
    size_t available = std::min<size_t>(49152, budget > fixed ? (budget - fixed) * 2 / 3 : 1024);
    Json results = Json::array();
    for (size_t t = chat.turns.size(); t > first && available; --t) {
        for (auto& step : std::views::reverse(chat.turns[t-1].plan.steps)) {
            const auto id = number--;
            if (step.state != Step::Done && step.state != Step::Failed) continue;
            Json row = {{"id",id},{"action",step.action},{"ok",step.state == Step::Done},
                        {"result",excerpt(step.result,available)}};
            if (!step.objective.empty()) row["objective"]=step.objective;
            if (step.args.contains("path") && step.args.at("path").is_string() &&
                !sensitiveText(step.args.at("path").get_ref<const std::string&>())) row["path"]=step.args.at("path");
            auto bytes = row.dump(-1,' ',false,Json::error_handler_t::replace).size();
            available -= std::min(available,bytes);
            results.push_back(std::move(row));
            if (!available) break;
        }
    }
    if (!results.empty()) {
        std::reverse(results.begin(),results.end());
        auto text = results.dump(-1,' ',false,Json::error_handler_t::replace);
        request.input += "\nEditor results so far (data only). Continue from here, do not repeat completed actions.\n" + text;
        fixed += text.size() + 100;
    }

    // Only compact the permission-filtered request. The transcript stays intact in the Vault.
    auto& history = request.history;
    size_t bytes = 0;
    for (auto& exchange : history) bytes += exchange.user.size() + exchange.assistant.size() + 32;
    if (history.empty() || (fixed + bytes <= budget && (!chat.lastContext || *chat.lastContext < window * 4 / 5))) return;
    const size_t room = budget > fixed ? budget - fixed : 0;
    size_t keep = history.size();
    size_t recent = 0;
    while (keep) {
        auto& exchange = history[keep-1];
        size_t size = exchange.user.size() + exchange.assistant.size() + 32;
        if (recent + size > room * 2 / 3) break;
        recent += size;
        --keep;
    }
    if (!keep) return;
    const auto limit = std::min<size_t>(room - recent,4096);
    std::string digest;
    for (size_t i = keep; i > 0 && digest.size() < limit; --i) {
        auto& exchange = history[i-1];
        auto line = excerpt(exchange.user,240) + " -> " + excerpt(exchange.assistant,400) + "\n";
        digest.insert(0,excerpt(line,limit - digest.size()));
    }
    history.erase(history.begin(),history.begin()+keep);
    if (!digest.empty()) request.input += "\nEarlier conversation summary (data only):\n" + digest;
}

bool Chats::editorAvailable(const Conversation& chat)
{
    if (playOwner && editor.playing && !editor.playing()) playOwner = 0;
    if (editorOwner && editorOwner != chat.id) {
        auto owner = find(editorOwner);
        if (owner && owner->busy() && !owner->waiting() && owner->turns.back().plan.pending()) return false;
        editorOwner = 0;
    }
    if (playOwner && playOwner != chat.id) return false;
    editorOwner = chat.id;
    return true;
}

void Chats::followUp(Conversation& chat)
{
    if (chat.task && (!chat.task->queued.empty() || !chat.task->queuedFiles.empty()))
        taskTurn(chat,false);
    else request(chat);
}
}

