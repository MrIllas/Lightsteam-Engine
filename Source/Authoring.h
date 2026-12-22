#pragma once
#include "ScriptRuntime.h"
#include "GameBuilder.h"
#include <map>
#include <future>
#include <thread>
#include <functional>
#include <optional>

class ModuleScene;
enum class RESOURCE_TYPE;
namespace Authoring {
using Scripts::Json;
struct Document {
    std::string path,id,text,disk;
    uint64_t revision=0;
    bool conflict=false;
    bool dirty() const { return conflict || text!=disk; }
};
struct Result {
    bool ok;
    Json data;
    std::string message() const { return data.value("message",""); }
};
enum class Control { Play, Stop, Pause, Resume, Tick };
enum class Change { Enable, Disable, Up, Down, Remove, Reassign };
enum class Language { Complete, Signature, Definition, References, Format, Rename };

class Project {
public:
    Result refresh();
    Result create(std::string path);
    Result relocate(std::string path, uint64_t revision, std::string destination);
    Result remove(std::string path, uint64_t revision);
    Result edit(std::string path, uint64_t revision, std::string text);
    Result save(std::string path, uint64_t revision, bool allowCompile = true);
    Result reload(std::string path, uint64_t revision);
    Result saveAll();
    Json documents() const;
    const auto& buffers() const { return files; }
    Json api() const;
    Json search(std::string term) const;
    Json assets() const;
    Json inspect(ModuleScene&, bool authored=false) const;
    Result compile(bool background=true, bool analysis=false);
    void poll();
    Result verify();
    Json status() const;
    const auto& types() const { return classes; }
    std::string assembly() const { return dll; }
    uint64_t version() const { return revision; }
    bool busy() const { return job.valid(); }
    Result language(Language action, std::string path, size_t line, size_t column, std::string name={});
    void drawGizmos(Application&, const std::string& selected);
    Result attach(ModuleScene&, std::string object, std::string type);
    Result change(ModuleScene&, std::string instance, Change change, std::string type={});
    Result setField(ModuleScene&, std::string instance, std::string field, Json value);
    Result duplicate(ModuleScene&, std::string object);
    Result resetField(ModuleScene&,std::string instance,std::string field);
    Result build(const GameBuilder::Settings&);
    Result sceneFile(ModuleScene&,const std::string& path,bool save);
    Result control(ModuleScene&, Control);
    Result validate(const Json& objects, std::function<void(std::string,RESOURCE_TYPE)> resource = {}) const;
    void setAutoCompile(bool value);
    bool autoCompile = true;
    bool awaitingPublication = false;
    void deferPublication();
    std::unique_ptr<Project> exportSnapshot() const;
private:
    std::map<std::string,Document> files;
    std::map<std::string,uint64_t> languageRevisions;
    uint64_t revision=1, published=0, requested=0;
    std::string dll;
    Json classes=Json::object(), diagnostics=Json::array();
    std::future<Json> job;
    bool analyze=false, pending=false, initialized=false;
    std::string output, state="Idle";
    const std::thread::id thread=std::this_thread::get_id();
    bool main() const { return std::this_thread::get_id()==thread; }
    Result finish(Json result);
    void generateProject();
};
Project& project();
}
