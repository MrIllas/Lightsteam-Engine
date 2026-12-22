#include "EmberChat.h"
#include <algorithm>
#include <set>

namespace Ember
{
namespace
{
    template<class T>
    void optional(Json& data,const char* key,const std::optional<T>& value)
    {
        if (value) data[key]=*value;
    }
    template<class T>
    void load(const Json& data,const char* key,std::optional<T>& value)
    {
        if (data.contains(key)) value=data.at(key).get<T>();
    }
    Json snapshot(const Conversation& chat)
    {
        Json turns=Json::array();
        for (auto& t:chat.turns) {
            Json steps=Json::array();
            for (auto& s:t.plan.steps) {
                auto args=s.action=="deliver_file"?Json::object():s.args;
                if (s.action=="deliver_file" && s.args.contains("name")) args["name"]=s.args.at("name");
                steps.push_back({{"action",s.action},{"args",args},{"result",s.result},{"state",s.state}});
                if (!s.decision.empty()) steps.back()["decision"]=s.decision;
                if (!s.objective.empty()) steps.back()["objective"]=s.objective;
                if (s.compilationFailed) steps.back()["compilationFailed"]=true;
            }
            Json row={{"user",t.messages.user},{"assistant",t.messages.assistant},{"error",t.error},
                {"sent",t.sent},{"elapsed",t.elapsedMs},{"modelName",t.modelName},{"effort",t.effort},
                {"attached",t.attached},{"generated",t.generated},{"required",t.plan.required},{"steps",steps},
                {"image",bool(t.image)},{"interrupted",t.interrupted || (chat.busy() && &t==&chat.turns.back())}};
            row["requests"]=t.requests;
            if (!t.skills.empty()) row["skills"]=t.skills;
            if (!t.excluded.empty()) row["excluded"]=t.excluded;
            for (auto& child:t.research)
                row["research"].push_back({{"step",child.step},{"task",child.assignment},{"status",child.job?"Stopped":child.status},
                    {"findings",child.findings},{"ms",child.elapsedMs},{"tokens",child.tokens}});
            if (!t.docs.empty()) row["docs"]=t.docs;
            row["partial"]=t.partial;
            if (t.continuation) row["continuation"]=true;
            if (!t.progress.empty()) row["progress"]=t.progress;
            if (t.archived) row["checklist"]=saveChecklist(*t.archived);
            optional(row,"input",t.usage.input);
            optional(row,"output",t.usage.output);
            optional(row,"cached",t.usage.cached);
            optional(row,"reasoning",t.usage.reasoning);
            optional(row,"total",t.usage.reportedTotal);
            optional(row,"firstText",t.firstTextMs);
            turns.push_back(std::move(row));
        }
        Json data={{"id",chat.id},{"profile",chat.profile},{"provider",int(chat.provider)},{"server",chat.endpoint},
            {"model",chat.model},{"title",chat.title},{"draft",chat.draft},{"pinned",chat.pinned},
            {"attached",chat.attached},{"turns",turns},{"elapsed",chat.elapsedMs},{"partial",chat.partialUsage}};
        if (!chat.mentions.empty()) data["mentions"]=chat.mentions;
        if (chat.task) data["task"]=saveChecklist(*chat.task);
        optional(data,"tokens",chat.tokens);
        optional(data,"context",chat.lastContext);
        for (auto& shot:chat.recentCaptures)
            if (!shot.file.empty()) data["screenshots"].push_back({{"window",shot.window},{"file",shot.file}});
        return data;
    }
    void restore(Conversation& c,const Json& data,const ImageOptions& image)
    {
        c.id=data.at("id");
        c.profile=data.at("profile");
        c.endpoint=data.at("server");
        c.provider=Provider(data.at("provider").get<int>());
        c.model=data.at("model");
        c.title=data.at("title");
        c.draft=data.at("draft");
        c.mentions=data.value("mentions",Mentions{});
        c.pinned=data.at("pinned");
        c.attached=data.at("attached").get<FileIds>();
        c.elapsedMs=data.at("elapsed");
        c.partialUsage=data.at("partial");
        load(data,"tokens",c.tokens);
        load(data,"context",c.lastContext);
        for (auto& row:data.at("turns")) {
            auto& t=c.turns.emplace_back();
            t.messages={row.at("user"),row.at("assistant")};
            t.error=row.at("error");
            t.sent=row.at("sent");
            t.elapsedMs=row.at("elapsed");
            t.effort=row.at("effort");
            t.modelName=row.at("modelName");
            t.attached=row.at("attached").get<FileIds>();
            t.generated=row.at("generated").get<FileIds>();
            t.plan.required=row.at("required");
            t.requests=row.value("requests",0);
            t.skills=row.value("skills",SkillPins{});
            t.excluded=row.value("excluded",std::set<std::string>{});
            for (auto& child:row.value("research",Json::array()))
                t.research.push_back({child.at("step"),child.at("task"),child.at("status"),child.at("findings"),child.at("ms"),child.at("tokens")});
            t.docs=row.value("docs",std::vector<std::string>{});
            t.partial=row.value("partial",false);
            t.continuation=row.value("continuation",false);
            t.progress=row.value("progress","");
            if (row.contains("checklist")) t.archived=readChecklist(row.at("checklist"));
            load(row,"input",t.usage.input);
            load(row,"output",t.usage.output);
            load(row,"cached",t.usage.cached);
            load(row,"reasoning",t.usage.reasoning);
            load(row,"total",t.usage.reportedTotal);
            load(row,"firstText",t.firstTextMs);
            if (row.at("image").get<bool>()) t.image=image;
            for (auto& item:row.at("steps")) {
                Step s{item.at("action"),item.at("args")};
                s.result=item.at("result");
                s.decision=item.value("decision","");
                s.objective=item.value("objective","");
                s.compilationFailed=item.value("compilationFailed",false);
                s.state=item.at("state")==Step::Done ? Step::Done : item.at("state")==Step::Failed ? Step::Failed : Step::Skipped;
                t.plan.steps.push_back(std::move(s));
            }
            // Restored editor operations are a transcript, never an executable queue.
            t.plan.next=t.plan.steps.size();
            t.interrupted=row.value("interrupted",false);
            if (t.interrupted) t.error="Interrupted. Completed changes are kept. Review them before retrying.";
        }
        if (data.contains("task")) {
            c.task=readChecklist(data.at("task"));
            if (c.task->first>=c.turns.size()) throw std::runtime_error("Invalid task history.");
            c.task->state=Checklist::Paused;
            c.task->reason="Reopened. Resume to continue.";
            c.turns.back().interrupted=false;
        }
    }
}

void Chats::openVault(const fs::path& project)
try {
    for (auto& chat:threads) chat.access={};
    if (fs::exists(project/"project.lightsteam")) ai.skills.setProject(fs::absolute(project));
    auto state=vault.open(project);
    std::list<Conversation> loaded;
    std::set<int> ids;
    for (const auto& data:state["chats"]) {
        auto& chat=loaded.emplace_back();
        restore(chat,data,ai.images());
        for (auto& shot:data.value("screenshots",Json::array())) {
            auto window=shot.at("window").get<std::string>();
            auto file=vault.files.find(shot.at("file").get<std::string>());
            if (file!=vault.files.end() && (file->second.sourceWindows & windowBit(window)) && chat.references(file->first))
                chat.recentCaptures.push_back({{},file->second.sourceWindows,true,window,file->first});
        }
        if (chat.id<=0 || chat.id>=INT_MAX || !ids.insert(chat.id).second) throw std::runtime_error("Invalid chat ID.");
        nextId=std::max(nextId,chat.id+1);
    }
    if (!loaded.empty()) threads.swap(loaded);
    selectActive();
} catch (...) {
    vault.root.clear();
    vault.files.clear();
    vault.error="Cannot open Ember's Vault. Existing data was preserved. Check vault.json and file access.";
    reportFailure("Opening Vault",vault.error);
}

bool Chats::saveVault()
{
    if (!vault.enabled()) return false;
    try {
        Json chats=Json::array();
        for (auto& chat:threads) chats.push_back(snapshot(chat));
        vault.save({{"chats",std::move(chats)}});
        nextSave=std::chrono::steady_clock::now()+std::chrono::seconds(1);
        return true;
    } catch (...) {
        const std::string message="Could not save Ember's Vault. Check disk space, write access and other open editors.";
        if (vault.error!=message) reportFailure("Saving Vault",message);
        vault.error=message;
        nextSave=std::chrono::steady_clock::now()+std::chrono::seconds(5);
        return false;
    }
}

bool Conversation::references(const std::string& id) const
{
    if (task && std::ranges::contains(task->queuedFiles,id)) return true;
    if (std::ranges::contains(attached,id)) return true;
    return std::ranges::any_of(turns,[&](auto& t){
        return std::ranges::contains(t.attached,id) || std::ranges::contains(t.generated,id);
    });
}

bool Conversation::canRead(const std::string& id, Permissions allowed) const
{
    return std::ranges::any_of(turns,[&](const Turn& turn){
        if (!turn.error.empty() || turn.plan.dismissed || (&turn!=&turns.back() && (turn.plan.required & ~allowed))) return false;
        return std::ranges::contains(turn.attached,id) || std::ranges::contains(turn.generated,id);
    });
}

void Chats::branch(int id)
{
    auto it=std::ranges::find(threads,id,&Conversation::id);
    if (it==threads.end() || it->busy() || !ai.active()) return;
    create();
    auto& chat=current();
    chat.title=std::string(it->label())+" (branch)";
    chat.draft=it->draft;
    chat.mentions=it->mentions;
    chat.attached=it->attached;
    chat.turns=it->turns;
    chat.task=it->task;
    if (chat.task) chat.task->setState(Checklist::Paused,"Review progress with the new model before continuing.");
    for (auto& shot:it->recentCaptures)
        if (!shot.file.empty()) chat.recentCaptures.push_back(shot);
    for (auto& turn:chat.turns) { turn.plan.once=0; turn.plan.blocked=0; }
    saveVault();
}

void Chats::attach(const fs::path& source)
{
    auto& item=vault.attach(source);
    auto& ids=current().attached;
    if (!std::ranges::contains(ids,item.id)) ids.push_back(item.id);
    saveVault();
}

File& Chats::deliver(Conversation& chat,Turn& turn,const std::string& name,const std::string& bytes)
{
    std::string family;
    for (auto& t:chat.turns) {
        for (const auto& id:t.generated) {
            auto it=vault.files.find(id);
            if (it!=vault.files.end() && lowerCase(it->second.name)==lowerCase(name)) family=it->second.family;
        }
    }
    auto& file=vault.store(name,bytes,true,family);
    turn.generated.push_back(file.id);
    saveVault();
    return file;
}

void Chats::transfer(const std::string& id,const std::string& target)
{
    auto& file=vault.byId(id);
    if (!vault.transfer || !file.asset.empty() || !importable(file.name) || extension(target)!=extension(file.name))
        throw std::runtime_error("Choose a supported Library destination with the original extension.");
    auto original=vault.path(file);
    if (!saveVault()) throw std::runtime_error("Cannot save the Vault before import. File kept.");
    auto asset=vault.transfer(original,target);
    if (asset.empty()) throw std::runtime_error("Import could not be verified. Vault file kept.");
    file.asset=asset;
    if (!saveVault()) {
        file.asset.clear();
        throw std::runtime_error("Imported, but could not save the link. Vault file kept.");
    }
    std::error_code ec;
    fs::remove(original,ec);
    if (ec) throw std::runtime_error("Imported and linked. Unable to remove the original Vault copy. Check file access.");
    fs::remove(original.parent_path(),ec);
}

void Chats::validateFiles(Conversation& chat,size_t first)
{
    auto& plan=chat.turns.back().plan;
    for (size_t i=first;i<plan.steps.size();++i) {
        auto& s=plan.steps[i];
        if (s.action!="read_attachment" && s.action!="import_from_vault") continue;
        auto id=s.args.at("id").get<std::string>();
        if (!chat.canRead(id,ai.permissions() | plan.once)) throw EditorIssue("Attach this file first.");
        auto& file=vault.byId(id);
        s.needs|=file.needs();
        if (s.action=="import_from_vault") {
            if (sourceCode(file.name)) s.needs|=Access::Code;
            s.approval="Move "+file.name+" to the Library? Scripts and shaders may compile.";
        }
        plan.required|=s.needs;
    }
}

Json Chats::fileAction(Conversation& chat,const Step& step)
{
    auto& turn=chat.turns.back();
    auto& a=step.args;
    if (step.action=="deliver_file") {
        auto bytes=a.contains("base64") ? unbase64(a.at("base64").get<std::string>()) : a.at("text").get<std::string>();
        auto& item=deliver(chat,turn,a.at("name"),bytes);
        chat.access.generated.insert(item.id);
        return {{"id",item.id},{"name",item.name}};
    }
    if (step.action=="read_attachment" || step.action=="import_from_vault") {
        auto id=a.at("id").get<std::string>();
        if (!chat.canRead(id,ai.permissions() | turn.plan.once)) throw std::runtime_error("Attach this file first.");
        if (step.action=="import_from_vault") transfer(id,a.at("path"));
        else {
            turn.requested.push_back(id);
            turn.plan.followUp=true;
        }
        return vault.byId(id).name;
    }
    return editor.execute(step);
}
}
