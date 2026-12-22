#pragma once
#include "EmberActions.h"
#include <filesystem>
#include <ctime>
#include <stop_token>

namespace Ember
{
    namespace fs = std::filesystem;
    using FileIds = std::vector<std::string>;

    std::string utf8(const fs::path& path);
    fs::path native(const std::string& path);
    std::string lowerCase(std::string value);
    std::string extension(const std::string& name);
    bool validFileName(const std::string& name);
    bool importable(const std::string& name);
    bool inVault(const fs::path& file);
    bool documentFile(const std::string& name);
    bool sourceCode(const std::string& name);
    bool imageFile(const std::string& name);
    bool modelFile(const std::string& name);
    bool textFile(const std::string& name);
    bool archiveFile(const std::string& name);
    std::string describeDocument(const fs::path& path);
    std::string sizeLabel(uint64_t bytes);

    struct File
    {
        std::string id, name, family, asset;
        int version = 1;
        bool generated = false;
        int64_t created = 0;
        Permissions sourceWindows = 0;
        Permissions needs() const;
    };

    struct Vault
    {
        fs::path root;
        std::map<std::string,File> files;
        std::string error;
        std::function<std::string(const std::string&)> resolve, identify;
        std::function<void(const std::string&)> reveal;
        std::function<std::string(const fs::path&,const std::string&)> transfer;
        std::function<std::string()> destination;
        std::function<FileIds()> drag;
        std::string projectRelative(const fs::path& absolute) const;
        fs::path path(const File& file) const;
        File& attach(const fs::path& source);
        File& store(std::string name,const std::string& bytes,bool generated=true,std::string family={});
        File& restore(const File& file);
        void rename(File& file,const std::string& name);
        void erase(const std::string& id);
        std::string describe(const File& file,const Profile* profile) const;
        void append(Request& request,const Profile& profile,const FileIds& ids) const;
        File& byId(const std::string& id);
        bool enabled() const { return !root.empty(); }
        Json open(const fs::path& project);
        void save(Json state);
    private:
        std::string revision;
        File& add(File file,const fs::path& source,const std::string* data);
    };

    std::string base64(std::string_view bytes);
    std::string unbase64(std::string_view bytes);
    void generateImages(const Profile&,const std::string& key,const Request&,std::stop_token,unsigned&,Result&);
    bool wantsImage(const std::string& text);
}
