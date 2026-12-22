#define NOMINMAX
#include "EmberVault.h"
#include "GameConfig.h"
#include "LSUUID.h"
#include <algorithm>
#include <format>
#include <windows.h>
#include <wincrypt.h>
#pragma comment(lib,"crypt32.lib")

namespace Ember
{
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(File,id,name,family,asset,version,generated,created,sourceWindows)

std::string utf8(const fs::path& path)
{
    auto s = path.generic_u8string();
    return {reinterpret_cast<const char*>(s.data()),s.size()};
}
fs::path native(const std::string& path) { return fs::path(std::u8string_view(reinterpret_cast<const char8_t*>(path.data()),path.size())); }
std::string lowerCase(std::string value)
{
    for (auto& ch : value) ch = char(std::tolower(static_cast<unsigned char>(ch)));
    return value;
}
std::string extension(const std::string& name) { return lowerCase(utf8(native(name).extension())); }
bool validFileName(const std::string& name)
{
    if (name.empty() || name.back()=='.' || name.back()==' ' || name.find_first_of("\\/:*?\"<>|")!=name.npos ||
        std::ranges::any_of(name,[](unsigned char c){ return c<32; })) return false;
    auto stem = lowerCase(name.substr(0,name.find('.')));
    return stem!="con" && stem!="prn" && stem!="nul" && stem!="aux" && stem!="conin$" && stem!="conout$" &&
        !(stem.size()==4 && (stem.starts_with("lpt") || stem.starts_with("com")) && std::isdigit(stem.back()));
}

static bool matches(const std::string& name,std::string_view types)
{
    const auto suffix = extension(name);
    return !suffix.empty() && types.contains(" "+suffix+" ");
}
bool documentFile(const std::string& name) { return matches(name," .md .markdown .txt .json "); }
bool sourceCode(const std::string& name) { return matches(name," .cs .shader .lss "); }
bool importable(const std::string& name) { return documentFile(name) || sourceCode(name) || matches(name," .fbx .dae .png .dds .tga .material .mat "); }
bool imageFile(const std::string& name) { return matches(name," .png .jpg .jpeg .bmp .gif .dds .tga .webp .tiff .tif .ico "); }
bool modelFile(const std::string& name) { return matches(name," .obj .fbx .dae "); }
bool archiveFile(const std::string& name) { return matches(name," .zip .7z .docx .pptx .xlsx "); }
bool textFile(const std::string& name)
{
    return sourceCode(name) || matches(name," .txt .md .markdown .json .xml .yaml .yml .toml .ini .csv .log .html .css .ts .tsx .jsx .js .py .c .h .cpp .hpp .cc .rs .java .go .rb .lua .glsl .vert .frag .hlsl .sql .sh .ps1 .svg .mat .material .sc ");
}

std::string sizeLabel(uint64_t bytes)
{
    if (bytes < 1024) return std::to_string(bytes)+" B";
    if (bytes < 1048576) return std::format("{:.1f} KiB",bytes/1024.);
    return std::format("{:.1f} MiB",bytes/1048576.);
}

bool inVault(const fs::path& file)
{
    for (const auto& part : fs::weakly_canonical(fs::absolute(file)))
        if (!_wcsicmp(part.c_str(),L"Ember's Vault")) return true;
    return false;
}

static void safe(const fs::path& p)
{
    auto flags=GetFileAttributesW(p.c_str());
    if (flags!=INVALID_FILE_ATTRIBUTES && (flags & FILE_ATTRIBUTE_REPARSE_POINT))
        throw std::runtime_error("Linked Vault paths are not supported.");
}
static bool validId(const std::string& id)
{
    return id.size()==36 && id.find_first_not_of("0123456789abcdefABCDEF-")==id.npos;
}
Permissions File::needs() const
{
    if (asset.empty()) return sourceWindows;
    return sourceWindows | Access::Library | ((sourceCode(name) || documentFile(name)) ? Access::Code : 0);
}

Json Vault::open(const fs::path& project)
{
    root.clear();
    files.clear();
    revision.clear();
    error.clear();
    auto folder = fs::canonical(project) / "Ember's Vault";
    safe(folder);
    for (auto sub : {"Attachments","Generated"}) {
        safe(folder/sub);
        fs::create_directories(folder/sub);
    }
    const auto index = folder/"vault.json";
    safe(index);
    Json data = Json::object();
    if (fs::exists(index)) {
        revision = GameFiles::read(index);
        data = Json::parse(revision);
        if (data.at("format") != 1) throw std::runtime_error("Unknown Vault format.");
        for (auto& item:data.at("files"))
            if (!item.contains("sourceWindows")) item["sourceWindows"]=0;
        data.at("files").get_to(files);
        for (auto& [id,file] : files)
            if (id!=file.id || !validId(id) || !validId(file.family) || !validFileName(file.name) || file.version<1)
                throw std::runtime_error("Invalid Vault entry.");
    }
    root = folder;
    return data;
}

void Vault::save(Json state)
{
    if (!enabled()) return;
    auto index = root/"vault.json";
    safe(root);
    safe(index);
    state["format"]=1;
    state["files"]=files;
    auto data=state.dump(-1,' ',false,Json::error_handler_t::replace);
    if (data==revision) return;
    if (fs::exists(index) ? GameFiles::read(index)!=revision : !revision.empty())
        throw std::runtime_error("This Vault changed in another editor. Reopen the project.");
    GameFiles::replace(index,data);
    revision=std::move(data);
}

fs::path Vault::path(const File& file) const
{
    if (!enabled() || !validFileName(file.name) || !validId(file.id)) throw std::runtime_error("Invalid Vault path.");
    if (!file.asset.empty()) {
        auto p = resolve ? resolve(file.asset) : "";
        if (!(p.starts_with("Assets/") || p.starts_with("Packages/")) || p.contains('\\') || p.contains("/../") ||
            extension(file.name)!=extension(p)) return {};
        fs::path current;
        for (auto& part : native(p)) { current/=part; safe(current); }
        return current;
    }
    safe(root);
    auto folder = root/(file.generated ? "Generated" : "Attachments");
    safe(folder);
    folder/=file.id;
    safe(folder);
    auto p=folder/native(file.name);
    safe(p);
    return p;
}

File& Vault::byId(const std::string& id)
{
    if (!files.contains(id)) throw std::runtime_error("File is no longer available.");
    auto& file=files.at(id);
    if (!file.asset.empty() && resolve) {
        const auto current=resolve(file.asset);
        if (!current.empty() && extension(current)==extension(file.name))
            file.name=utf8(native(current).filename());
    }
    return file;
}
File& Vault::add(File file,const fs::path& source,const std::string* data)
{
    file.id=LS_UUID::Generate();
    file.created=std::time(nullptr);
    if (file.family.empty()) file.family=file.id;
    for (auto& [id,other]:files)
        if (file.family==other.family) file.version=std::max(file.version,other.version+1);
    if (file.asset.empty()) {
        const auto target=path(file);
        if (!fs::create_directory(target.parent_path())) throw std::runtime_error("Cannot reserve a Vault folder.");
        if (data) GameFiles::replace(target,*data);
        else {
            auto temp=target.parent_path()/"copy.tmp";
            if (target==temp) temp+=L".part";
            try {
                fs::copy_file(source,temp);
                fs::rename(temp,target);
            } catch (...) {
                std::error_code ec;
                fs::remove(temp,ec);
                throw;
            }
        }
    }
    return files.emplace(file.id,file).first->second;
}
std::string Vault::projectRelative(const fs::path& absolute) const
{
    auto prefix=root.parent_path().native();
    if (!prefix.ends_with(L'\\')) prefix+=L'\\';
    const auto& path=absolute.native();
    if (path.size()<=prefix.size() || _wcsnicmp(path.c_str(),prefix.c_str(),prefix.size())) return {};
    return utf8(path.substr(prefix.size()));
}
File& Vault::attach(const fs::path& source)
{
    if (!fs::is_regular_file(source)) throw std::runtime_error("Choose a regular file.");
    const auto absolute=fs::canonical(source);
    if (inVault(absolute)) {
        for (auto& [id,file]:files)
            if (file.asset.empty() && path(file)==absolute) return file;
        throw std::runtime_error("Use the Vault browser to attach a saved file.");
    }
    File file;
    file.name=utf8(absolute.filename());
    auto relative=projectRelative(absolute);
    if (lowerCase(relative).starts_with("assets/") || lowerCase(relative).starts_with("packages/")) {
        file.asset=identify ? identify(relative) : "";
        if (file.asset.empty()) throw std::runtime_error("This Library item has no registered asset ID.");
        for (auto& [id,item]:files) if (item.asset==file.asset) return byId(id);
    }
    return add(file,absolute,nullptr);
}
File& Vault::store(std::string name,const std::string& bytes,bool generated,std::string family)
{
    File file;
    file.name=std::move(name);
    file.family=std::move(family);
    file.generated=generated;
    return add(file,{},&bytes);
}
File& Vault::restore(const File& file)
{
    File copy;
    copy.family=file.family;
    copy.sourceWindows=file.sourceWindows;
    copy.generated=file.generated;
    copy.name=file.name;
    return add(copy,path(file),nullptr);
}
void Vault::erase(const std::string& id)
{
    auto& file=byId(id);
    if (!file.asset.empty()) throw std::runtime_error("Manage imported files in the Library.");
    auto p=path(file);
    if (fs::is_regular_file(p)) fs::remove(p);
    std::error_code ec;
    fs::remove(p.parent_path(),ec);
    files.erase(id);
}
void Vault::rename(File& file,const std::string& name)
{
    if (!file.asset.empty() || !validFileName(name) || extension(name)!=extension(file.name))
        throw std::runtime_error("Choose a valid filename with the same extension.");
    File next=file;
    next.name=name;
    auto target=path(next);
    if (fs::exists(target)) throw std::runtime_error("This name already exists.");
    fs::rename(path(file),target);
    file.name=name;
}

std::string base64(std::string_view bytes)
{
    const DWORD flags=CRYPT_STRING_BASE64|CRYPT_STRING_NOCRLF;
    DWORD size=0;
    auto data=reinterpret_cast<const BYTE*>(bytes.data());
    if (bytes.empty() || !CryptBinaryToStringA(data,DWORD(bytes.size()),flags,nullptr,&size))
        throw std::runtime_error("Cannot encode empty or invalid data.");
    std::string result(size,'\0');
    if (!CryptBinaryToStringA(data,DWORD(bytes.size()),flags,result.data(),&size))
        throw std::runtime_error("Cannot encode attachment.");
    result.resize(size);
    return result;
}
std::string unbase64(std::string_view bytes)
{
    DWORD size=0;
    auto decode=[&](BYTE* out){return CryptStringToBinaryA(bytes.data(),DWORD(bytes.size()),CRYPT_STRING_BASE64,out,&size,nullptr,nullptr);};
    if (bytes.empty() || !decode(nullptr) || !size) throw std::runtime_error("Invalid encoded file.");
    std::string data(size,'\0');
    if (!decode(reinterpret_cast<BYTE*>(data.data()))) throw std::runtime_error("Invalid encoded file.");
    return data;
}
}
