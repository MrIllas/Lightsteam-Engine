#include "EmberSkills.h"
#include "GameConfig.h"
#include <Windows.h>
#include <bcrypt.h>
#include <algorithm>
#include <fstream>
#include <sstream>

#pragma comment(lib,"bcrypt.lib")

namespace Ember
{
void saveSkillSettings(const fs::path& path,const std::string& data,std::string& revision);
namespace
{
    bool changed(std::shared_ptr<void>& watch,const fs::path& path)
    {
        if (watch && WaitForSingleObject(watch.get(),0)==WAIT_TIMEOUT) return false;
        if (watch && FindNextChangeNotification(watch.get())) return true;
        watch.reset();
        auto handle=FindFirstChangeNotificationW(path.c_str(),TRUE,FILE_NOTIFY_CHANGE_FILE_NAME |
            FILE_NOTIFY_CHANGE_DIR_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_SIZE);
        if (handle!=INVALID_HANDLE_VALUE) watch={handle,FindCloseChangeNotification};
        return true;
    }

    std::string digest(const std::string& data)
    {
        unsigned char bytes[32];
        if (BCryptHash(BCRYPT_SHA256_ALG_HANDLE,nullptr,0,(PUCHAR)data.data(),ULONG(data.size()),bytes,sizeof(bytes)) < 0)
            throw std::runtime_error("Cannot verify content.");
        std::string result;
        constexpr char hex[]="0123456789abcdef";
        for (auto byte:bytes) { result+=hex[byte>>4]; result+=hex[byte&15]; }
        return result;
    }

    bool slug(char c) { return (c>='a' && c<='z') || (c>='0' && c<='9') || c=='-'; }

    void checkPath(const fs::path& path)
    {
        auto flags=GetFileAttributesW(path.c_str());
        if (flags==INVALID_FILE_ATTRIBUTES || (flags & FILE_ATTRIBUTE_REPARSE_POINT))
            throw std::runtime_error("Missing or linked files are unsupported.");
    }

    std::string readBounded(const fs::path& path,size_t limit)
    {
        checkPath(path);
        if (!fs::is_regular_file(path) || fs::file_size(path)>limit || fs::hard_link_count(path)>1)
            throw std::runtime_error("File is too large or linked.");
        return GameFiles::read(path);
    }

    void validateText(const std::string& value)
    {
        if (value.size()>65536 || value.contains('\0') || sensitiveText(value))
            throw std::runtime_error("Use text up to 64 KiB without credentials.");
        (void)Json(value).dump();
    }

    std::string trim(std::string text)
    {
        text.erase(0,text.find_first_not_of(" \t\r"));
        text.erase(text.find_last_not_of(" \t\r")+1);
        if (text.size()>1 && (text.front()=='"' || text.front()=='\'') && text.back()==text.front())
            return text.substr(1,text.size()-2);
        return text;
    }

    void copyPackage(const Skill& item, const fs::path& dest)
    {
        fs::create_directories(dest);
        checkPath(dest);
        for (auto& [file,bytes]:item.files) GameFiles::write(dest/native(file),bytes);
    }
}

std::set<std::string> skillNames(std::string_view text, bool allowAt)
{
    std::set<std::string> names;
    for (size_t i=0;i<text.size();++i) {
        if (text[i]!='$' && !(allowAt && text[i]=='@')) continue;
        if (i && (std::isalnum((unsigned char)text[i-1]) || text[i-1]=='_' || text[i-1]=='\\')) continue;
        size_t end=i+1;
        while (end<text.size() && slug(text[end])) ++end;
        if (end>i+1 && text[i+1]>='a' && text[i+1]<='z' && (end==text.size() || text[end]!='_'))
            names.emplace(text.substr(i+1,end-i-1));
        i=end-1;
    }
    return names;
}

Skill inspectSkill(const fs::path& folder)
{
    checkPath(folder);
    Skill item;
    size_t left=8*1024*1024;
    int count=0;
    for (auto& e:fs::recursive_directory_iterator(folder)) {
        checkPath(e.path());
        auto file=utf8(e.path().filename());
        if (++count>256 || file.starts_with('.') || !validFileName(file) || extension(file)==".pem" || extension(file)==".key")
            throw std::runtime_error("Use up to 256 entries without hidden or private files.");
        if (e.is_directory()) continue;
        auto path=utf8(e.path().lexically_relative(folder));
        auto data=readBounded(e.path(),(std::min)(left,size_t(4*1024*1024)));
        left-=data.size();
        if (path.starts_with("scripts/") || extension(file)==".py" || extension(file)==".ps1" || extension(file)==".sh")
            item.scripts=true;
        item.files.emplace(path,std::move(data));
    }
    if (!item.files.contains("SKILL.md")) throw std::runtime_error("Choose a folder containing SKILL.md.");
    validateText(item.instructions());
    std::istringstream input(item.instructions());
    std::string line, signature;
    if (item.instructions().starts_with("\xef\xbb\xbf")) input.seekg(3);
    if (!std::getline(input,line) || trim(line)!="---") throw std::runtime_error("Missing SKILL.md front matter.");
    bool multiline=false,closed=false;
    while (std::getline(input,line)) {
        if (trim(line)=="---") { closed=true; break; }
        if (multiline && line.starts_with(' ')) { item.description+=" "+trim(line); continue; }
        multiline=false;
        if (line.starts_with("name:")) item.name=trim(line.substr(5));
        if (line.starts_with("description:")) {
            item.description=trim(line.substr(12));
            if (item.description.starts_with('|') || item.description.starts_with('>')) { multiline=true; item.description.clear(); }
        }
    }
    item.description=trim(item.description);
    if (!closed || item.name.empty() || item.name.size()>64 || !std::ranges::all_of(item.name,slug) ||
        !validFileName(item.name) || item.name.front()<'a' || item.name.ends_with('-') || item.name.contains("--") ||
        item.description.empty() || item.description.size()>2048 || !(input >> std::ws) || input.eof())
        throw std::runtime_error("SKILL.md needs a lowercase hyphenated name, description and instructions.");
    item.title=item.name;
    if (auto meta=item.files.find("agents/openai.yaml");meta!=item.files.end()) {
        std::istringstream yaml(meta->second);
        while (std::getline(yaml,line)) if (trim(line).starts_with("display_name:")) item.title=trim(trim(line).substr(13));
        validateText(item.title);
    }
    for (auto& [path,data]:item.files) signature+=std::to_string(path.size())+":"+path+digest(data);
    item.revision=digest(signature);
    return item;
}

void Skills::open(const fs::path& prefs,const fs::path& source)
try {
    directory=prefs;
    bundled=source;
    settings=Json::object();
    entries.clear();
    defaults.clear();
    revision.clear();
    bundledWatch.reset();
    userWatch.reset();
    concurrency=3;
    textOnly=false;
    fs::create_directories(directory/"skills");
    refresh(true);
} catch (...) { error="Could not open skills.json."; }

fs::path Skills::folder(const Skill& item) const
{
    return (item.bundled ? bundled : directory/"skills") / native(item.name);
}

void Skills::scan()
{
    error.clear();
    entries.clear();
    defaults.clear();
    for (bool builtin:{true,false}) {
        auto root=builtin ? bundled : directory/"skills";
        if (!fs::exists(root)) continue;
        checkPath(root);
        for (auto& e:fs::directory_iterator(root)) {
            if (!e.is_directory()) continue;
            auto name=utf8(e.path().filename());
            try {
                auto item=inspectSkill(e.path());
                if (item.name!=name) throw std::runtime_error("Folder and skill names differ.");
                item.bundled=builtin;
                if (builtin) defaults.insert(name);
                auto& config=settings["skills"][name];
                if (config.is_null()) config=Json::object();
                item.enabled=config.value("enabled",true);
                item.automatic=config.value("automatic",false);
                if (builtin && !config.contains("original")) {
                    config["original"]=item.revision;
                    trust(item);
                }
                item.trusted=config.value(builtin?"original":"approved","")==item.revision;
                entries[name]=std::move(item);
            } catch (const std::exception& ex) {
                if (!builtin) entries.erase(name);
                error+=name+" - "+ex.what()+"\n";
            }
        }
    }
}

void Skills::refresh(bool force)
{
    auto now=std::chrono::steady_clock::now();
    if (!force && now<next) return;
    next=now+std::chrono::seconds(2);
    if (!directory.empty()) try {
        auto path=directory/"skills.json";
        auto latest=fs::exists(path)?GameFiles::read(path):std::string{};
        if (latest!=revision) {
            settings=latest.empty()?Json::object():Json::parse(latest);
            concurrency=std::clamp(settings.value("concurrency",3),1,8);
            textOnly=settings.value("textOnly",false);
            revision=std::move(latest);
            force=true;
        }
        bool engineChanged=changed(bundledWatch,bundled);
        bool importedChanged=changed(userWatch,directory/"skills");
        if (force || engineChanged || importedChanged) scan();
    } catch (...) { error="Cannot refresh skill folders or skills.json."; }
    readProject();
}

void Skills::save()
{
    if (directory.empty()) throw std::runtime_error("Preferences unavailable.");
    settings["concurrency"]=concurrency;
    settings["textOnly"]=textOnly;
    for (auto& [name,item]:entries) {
        auto& config=settings["skills"][name];
        config["enabled"]=item.enabled;
        config["automatic"]=item.automatic;
    }
    fs::create_directories(directory);
    saveSkillSettings(directory/"skills.json",settings.dump(2),revision);
}

void Skills::trust(const Skill& item)
{
    auto cache=directory/"skill-versions"/item.revision;
    if (!fs::exists(cache)) copyPackage(item,cache);
    if (inspectSkill(cache).revision!=item.revision) throw std::runtime_error("Skill snapshot is damaged.");
    auto& config=settings["skills"][item.name];
    config[item.bundled?"original":"approved"]=item.revision;
    config["versions"][item.revision]=true;
    save();
}

Skill Skills::pinned(const std::string& name,const std::string& revision) const
{
    if (!entries.contains(name) || !entries.at(name).enabled || revision.size()!=64 ||
        revision.find_first_not_of("0123456789abcdef")!=revision.npos ||
        !settings.at("skills").at(name).at("versions").contains(revision))
        throw std::runtime_error("Review or remove $"+name+" to continue.");
    auto& item=entries.at(name);
    if (item.revision==revision && item.trusted) return item;
    auto snapshot=inspectSkill(directory/"skill-versions"/revision);
    if (snapshot.name!=name || snapshot.revision!=revision) throw std::runtime_error("Skill version unavailable.");
    return snapshot;
}

std::string Skills::unavailable(const SkillPins& pins) const
{
    for (auto& [name,pin]:pins)
        if (!entries.contains(name) || !entries.at(name).enabled)
            return "Enable or remove $"+name+" to continue.";
    return {};
}

void Skills::install(const Skill& item,bool replace)
{
    auto root=directory/"skills";
    auto dest=root/native(item.name);
    if (!replace && (entries.contains(item.name) || fs::exists(dest))) throw std::runtime_error("Confirm replacement first.");
    fs::create_directories(root);
    checkPath(root);
    auto stage=directory/("skill-import-"+item.revision);
    if (fs::exists(stage)) throw std::runtime_error("An unfinished import exists.");
    copyPackage(item,stage);
    auto checked=inspectSkill(stage);
    if (checked.name!=item.name || checked.revision!=item.revision) throw std::runtime_error("Skill changed during import.");
    if (fs::exists(dest)) remove(item.name);
    fs::rename(stage,dest);
    trust(checked);
    refresh(true);
}

void Skills::remove(const std::string& name)
{
    auto& item=entries.at(name);
    if (item.bundled) throw std::runtime_error("Engine defaults are protected.");
    auto archive=directory/"removed-skills";
    fs::create_directories(archive);
    checkPath(archive);
    fs::rename(folder(item),archive/(name+"-"+std::to_string(std::chrono::system_clock::now().time_since_epoch().count())));
    settings["skills"][name].erase("approved");
    save();
    refresh(true);
}

void Skills::setProject(const fs::path& root)
{
    project=root/"AGENTS.md";
    readProject();
}

void Skills::readProject()
try {
    projectTrusted=false;
    agents.clear();
    projectError.clear();
    if (project.empty()) return;
    if (!fs::exists(project)) {
        HANDLE file=CreateFileW(project.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        if (file!=INVALID_HANDLE_VALUE) CloseHandle(file);
    }
    auto content=readBounded(project,65536);
    validateText(content);
    agents=std::move(content);
    auto& approved=settings["projects"][utf8(project)];
    projectTrusted=agents.empty() || approved==digest(agents);
} catch (...) { projectError="Cannot read AGENTS.md. Check access, links, credentials and the 64 KiB limit."; }

void Skills::trustProject(const std::string& reviewed)
{
    readProject();
    if (!projectError.empty() || reviewed!=agents) throw std::runtime_error("AGENTS.md changed. Review it again.");
    settings["projects"][utf8(project)]=digest(agents);
    save();
    projectTrusted=true;
}

void Skills::saveProject(const std::string& original,const std::string& content)
{
    validateText(content);
    readProject();
    if (!projectError.empty() || agents!=original) throw std::runtime_error("AGENTS.md changed on disk. Your draft was preserved.");
    GameFiles::replace(project,content);
    trustProject(content);
}
}
