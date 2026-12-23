#include "GameBuilder.h"
#include "Primitives.h"
#include "EmberPaths.h"
#include "Authoring.h"
#include "GameArchive.h"
#include "SceneFormat.h"
#include "Prefabs.h"
#include "Resource.h"
#include "Component.h"
#include "Shader.h"
#include "BaseShaders.h"
#include "LSUUID.h"
#include "MeshRenderer.h"
#include "MeshImporter.h"
#include "ShaderUniform.h"
#include <algorithm>
#include <map>
#include <set>
#include <SDL3/SDL.h>
#include <stdexcept>

namespace fs = std::filesystem;
using Json = nlohmann::ordered_json;
using Type = RESOURCE_TYPE;

namespace {
constexpr auto settingsFile = "BuildSettings.json";

fs::path projectFile(const std::string& path, const fs::path& folder)
{
    auto file = fs::weakly_canonical(path);
    auto relative = file.lexically_relative(fs::canonical(folder));
    if (relative.empty() || *relative.begin() == ".." || !fs::is_regular_file(file))
        throw std::runtime_error("Missing or invalid " + folder.string() + " file: " + path);
    return file;
}

struct Asset {
    Type type;
    std::string source, project, name, version, model;
};

class Exporter {
    GameArchive archive;
    std::map<std::string, Asset> assets;
    std::map<std::string, Graphics::Program> programs;
    Json database = Json::object();
    const Authoring::Project* scripting = nullptr;
    std::set<std::string> packingPrefabs;

    Prefabs::Reader prefabSource = [this](const std::string& id) -> Json {
        auto it = assets.find(id);
        if (it==assets.end() || it->second.type!=Type::PREFAB)
            throw std::runtime_error("Missing prefab " + id);
        auto& path = it->second.source;
        auto file = projectFile(path,path.starts_with("Packages/") ? "Packages" : "Assets");
        return Json::parse(GameFiles::read(file)).at("GameObjects");
    };

    void registerAsset(const std::string& id, const Asset& asset)
    {
        if (id.empty() || id.find_first_not_of("0123456789abcdefABCDEF-") != std::string::npos ||
            !assets.emplace(id, asset).second)
            throw std::runtime_error("Invalid or duplicate resource UUID: " + id + " in " + asset.source);
    }

    void indexAssets(const fs::path& folder)
    {
        if (!fs::exists(folder)) return;
        for (auto& entry : fs::recursive_directory_iterator(folder)) {
            auto path = entry.path();
            if (path.extension() != ".meta" || !entry.is_regular_file()) continue;
            auto source = path;
            source.replace_extension();
            if (!fs::is_regular_file(source)) continue;
            try {
                auto meta = Json::parse(GameFiles::read(path));
                auto type = meta.at("Type").get<Type>();
                if (type == Type::UNKNOWN || type == Type::SCENE || type == Type::SCRIPT || IsEditorDocument(type)) continue;
                auto id = meta.at("UUID").get<std::string>();
                registerAsset(id, {type, source.generic_string(), meta.at("Project Filepath"),
                    meta.value("Name", ""), meta.value("Version", ""), ""});
                if (type == Type::MODEL)
                    for (auto& mesh : meta.at("Model Meshes"))
                        registerAsset(mesh.at("Uuid"), {Type::MESH, source.generic_string(),
                            mesh.at("Project Path"), "", "", id});
            } catch (const std::exception& e) {
                throw std::runtime_error(path.string() + ": " + e.what());
            }
        }
    }

    void collect(const Json& objects)
    {
        for (auto& node : objects) {
            if (node.contains("Prefab")) include(node.at("Prefab").at("Asset"), Type::PREFAB);
            for (auto& c : node.at("Components")) {
                switch (c.at("Type").get<int>()) {
                case MESH_RENDERER: {
                    auto id = c.value("Mesh Uuid", "");
                    if (id.empty() && c.value("Active", false))
                        throw std::runtime_error("Missing mesh on " + node.at("Name").get<std::string>());
                    if (!id.empty()) {
                        include(id, Type::MESH);
                        auto model = c.value("Model Uuid", "");
                        if (!model.empty() && assets.at(id).model != model)
                            throw std::runtime_error("Invalid model for mesh " + id);
                    }
                    break;
                }
                case MATERIAL: include(c.value("Material Uuid", ""), Type::MATERIAL); break;
                case TESTING: include(c.value("Texture Uuid", ""), Type::TEXTURE); break;
                }
            }
        }
    }

    void include(const std::string& id, Type required)
    {
        if (id.empty() && required != Type::UNKNOWN) return;
        auto found = assets.find(id);
        if (found == assets.end()) throw std::runtime_error("Missing resource " + id);
        auto& asset = found->second;
        if (required != Type::UNKNOWN && asset.type != required)
            throw std::runtime_error("Incorrect resource type for " + id);
        if (database.contains(id)) return;
        try {
            std::string bytes, path;
            if (asset.type != Type::SHADER && asset.type != Type::PREFAB) bytes = GameFiles::read(projectFile(asset.project, "Project"));
            switch (asset.type) {
            case Type::PREFAB: {
                if (!packingPrefabs.insert(id).second) return;
                auto rows = Prefabs::resolve(id,prefabSource);
                auto result = scripting->validate(rows,[&](std::string dependency, Type expected) {
                    include(dependency,expected);
                });
                if (!result.ok) throw std::runtime_error(result.message());
                collect(rows);
                Prefabs::stripLinks(rows);
                path = "Prefabs/" + id + ".prefab";
                bytes = Json{{"GameObjects",rows}}.dump();
                packingPrefabs.erase(id);
                break;
            }
            case Type::MODEL: {
                path = "Models/" + id + ".mdl";
                auto model = Json::parse(bytes);
                SceneFormat::validate({{"GameObjects", model.at("Model")}}, false);
                collect(model.at("Model"));
                break;
            }
            case Type::MESH: {
                path = "Meshes/" + id + ".mh";
                MeshImporter::DecodeMesh(bytes);
                break;
            }
            case Type::MATERIAL: {
                path = "Materials/" + id + ".material";
                auto material = Json::parse(bytes);
                auto shader=material.value("Shader Uuid", "");
                include(shader, Type::SHADER);
                std::set<std::string> names;
                for (auto& u : material.at("Uniforms")) {
                    auto name=u.at("Name").get<std::string>();
                    if (u.at("Type")==Graphics::Sampler2D) include(u.at("Value"), Type::TEXTURE);
                    ShaderUniform::Validate(u);
                    if (!names.insert(name).second) throw std::runtime_error("Duplicate uniform "+name);
                    if (!shader.empty())
                        for (auto& f:programs.at(shader).uniforms)
                            if (f.name==name && u.at("Type")!=f.type)
                                throw std::runtime_error("Uniform type mismatch for "+name+" in "+assets.at(shader).source);
                }
                bytes = material.dump();
                break;
            }
            case Type::SHADER:
                path = "Shaders/" + id + ".lssbin";
                bytes = Shader::CompileForPlayer(GameFiles::read(projectFile(asset.source, "Assets")));
                programs.emplace(id,Shader::DecodeProgram(bytes));
                break;
            case Type::TEXTURE:
                path = "Textures/" + id + ".dds";
                if (bytes.size() < 128 || !bytes.starts_with("DDS ")) throw std::runtime_error("Invalid DDS.");
                break;
            default: throw std::runtime_error("Unsupported resource type.");
            }
            archive.add(path, bytes);
            database[id] = {{"type", asset.type}, {"path", path}, {"name", asset.name},
                {"version", asset.version}, {"model", asset.model}};
        } catch (const std::exception& e) {
            throw std::runtime_error(asset.source + " (" + id + "): " + e.what());
        }
    }

public:
    Exporter(const fs::path& data, bool compress) : archive(data, compress) {}

    void run(const GameBuilder::Settings& settings, const fs::path& data, const Authoring::Project& scripts)
    {
        scripting = &scripts;
        indexAssets("Assets");
        indexAssets("Packages");
        GameConfig game = settings.game;
        std::erase_if(game.scenes, [&](const std::string& path) {
            return std::find(settings.disabledScenes.begin(), settings.disabledScenes.end(), path)
                != settings.disabledScenes.end();
        });
        if (game.scenes.empty()) throw std::runtime_error("Enable at least one scene.");
        std::set<std::string> paths;
        for (auto& path : game.scenes) {
            try {
                auto file = projectFile(path, "Project/Scenes");
                if (file.extension() != ".sc") throw std::runtime_error("Expected a .sc scene.");
                auto scene = Json::parse(GameFiles::read(file));
                Prefabs::refresh(scene.at("GameObjects"),true,prefabSource);
                SceneFormat::validate(scene, true);
                auto result=scripts.validate(scene.at("GameObjects"),[&](std::string id,Type expected){
                    include(id,expected);
                });
                if (!result.ok) throw std::runtime_error(result.message());
                collect(scene.at("GameObjects"));
                Prefabs::stripLinks(scene.at("GameObjects"));
                auto name = "Scenes/" + file.filename().generic_string();
                if (!paths.insert(name).second) throw std::runtime_error("Duplicate scene filename.");
                archive.add(name, scene.dump());
                path = name;
            } catch (const std::exception& e) {
                throw std::runtime_error(path + ": " + e.what());
            }
        }
        for (const auto& [id,asset] : assets) {
            if (asset.type!=Type::MESH && asset.type!=Type::MATERIAL) continue;
            const fs::path file=asset.source;
            if (file.parent_path()!=Primitives::folder) continue;
            include(id,asset.type);
            database[id]["primitive"]=file.filename().generic_string();
        }
        for (auto& id : settings.include) include(id, Type::UNKNOWN);
        Json requirements = {{"vulkan","1.3"}};
        auto describe = [&](const std::string& path, const Graphics::Program& program) {
            auto r = Graphics::validateProgram(program);
            requirements["programs"][path] = {{"shaderFloat64",r.shaderFloat64},
                {"uniformBlockBytes",r.uniformBlockBytes},{"sampledImages",r.sampledImages}};
        };
        for (auto& [id,program] : programs) describe(database.at(id).at("path").get<std::string>(),program);
        auto builtin = [&](const std::string& path, const Graphics::Program& program) {
            describe(path,program);
            archive.add(path,Shader::PackProgram(program));
        };
        builtin("Shaders/Base.lssbin", Graphics::compile(InEngineShaders::baseVertex, InEngineShaders::baseFragment));
        builtin("Shaders/Gizmos.lssbin", Graphics::compile(InEngineShaders::gizmoVertex, InEngineShaders::gizmoFragment));
        archive.add("ResourceDatabase.json", database.dump());
        archive.finish();
        Json manifest = game;
        manifest["format"] = 1;
        manifest["shaderRequirements"] = std::move(requirements);
        GameFiles::write(data / "GameConfig.json", manifest.dump(2));
    }
};

// Convert the ICO directory into a Windows group resource with one RT_ICON per image.
void setIcon(const fs::path& exe, const fs::path& icon)
{
    for (const auto& part:fs::weakly_canonical(fs::absolute(icon)))
        if (!_wcsicmp(part.c_str(),L"Ember's Vault")) throw std::runtime_error("Import the icon into the Library first.");
    auto file = GameFiles::read(icon);
    auto word = [&](size_t i) { uint16_t n; memcpy(&n, file.data() + i, 2); return n; };
    auto dword = [&](size_t i) { uint32_t n; memcpy(&n, file.data() + i, 4); return n; };
    if (file.size() < 6 || word(0) || word(2) != 1 || !word(4) || file.size() < 6u + 16u * word(4))
        throw std::runtime_error("Select a valid .ico file.");
    auto handle = BeginUpdateResourceW(exe.c_str(), FALSE);
    if (!handle) throw std::runtime_error("Cannot update application icon.");
    std::string group = file.substr(0, 6);
    bool ok = true;
    for (unsigned i = 0; ok && i < word(4); ++i) {
        size_t pos = 6 + i * 16;
        auto bytes = dword(pos + 8), offset = dword(pos + 12);
        WORD id = WORD(i + 1);
        group.append(file, pos, 12);
        group.append(reinterpret_cast<const char*>(&id), sizeof id);
        ok = bytes && uint64_t(offset) + bytes <= file.size() &&
            UpdateResourceW(handle, MAKEINTRESOURCEW(3), MAKEINTRESOURCEW(id), 0, file.data() + offset, bytes);
    }
    ok = ok && UpdateResourceW(handle, MAKEINTRESOURCEW(14), MAKEINTRESOURCEW(1), 0, group.data(), DWORD(group.size()));
    if (!EndUpdateResourceW(handle, !ok) || !ok) throw std::runtime_error("Invalid or unreadable icon.");
}
}

GameBuilder::Settings GameBuilder::loadSettings()
{
    if (!fs::exists(settingsFile)) return {};
    return Json::parse(GameFiles::read(settingsFile)).get<Settings>();
}

void GameBuilder::saveSettings(const Settings& settings)
{
    GameFiles::replace(settingsFile, Json(settings).dump(2));
}

fs::path GameBuilder::build(const Settings& settings)
{
    settings.game.validate();
    auto& scripts=Authoring::project();
    auto compiled=scripts.verify();
    if (!compiled.ok) throw std::runtime_error(compiled.message());
    return package(settings,scripts,{});
}

fs::path GameBuilder::package(const Settings& settings,const Authoring::Project& scripts,std::stop_token stop)
{
    settings.game.validate();
    if (settings.output.empty()) throw std::runtime_error("Select an output folder.");
    auto output = fs::weakly_canonical(fs::absolute(settings.output));
    if (Ember::vaultPath(output)) throw std::runtime_error("Choose an output folder outside Ember's Vault.");
    for (auto folder : {"Assets", "Packages", "Project"}) {
        auto relative = output.lexically_relative(fs::weakly_canonical(fs::absolute(folder)));
        if (!relative.empty() && *relative.begin() != "..")
            throw std::runtime_error("Choose an output folder outside Assets, Packages and Project.");
    }
    fs::create_directories(output);
    auto staging = output / (".lightsteam-" + LS_UUID::Generate());
    if (!fs::create_directory(staging)) throw std::runtime_error("Cannot create temporary build directory.");
    try {
        auto bin = GameFiles::binaries();
        auto name = settings.game.product + ".exe";
        auto exe = staging / name;
        fs::copy_file(bin / "LightsteamPlayer.exe", exe);
        if (!settings.icon.empty()) setIcon(exe, settings.icon);
        for (auto dll : {"SDL3.dll", "physfs.dll", "DevIL.dll", "ILU.dll", "libpng16.dll",
                         "zlib.dll"})
            fs::copy_file(bin / dll, staging / dll);
        if (settings.symbols) fs::copy_file(bin / "LightsteamPlayer.pdb", staging / "LightsteamPlayer.pdb");
        fs::copy(bin / "Licences", staging / "Licences", fs::copy_options::recursive);
        if (!scripts.assembly().empty()) {
            // Runtime libraries have long names, and staging includes a UUID.
            fs::copy(bin / "DotNet", fs::path(L"\\\\?\\" + (staging / "DotNet").wstring()), fs::copy_options::recursive);
            auto managed=staging/"Managed";
            fs::create_directory(managed);
            for (auto file:{"Lightsteam.dll","Lightsteam.runtimeconfig.json","Lightsteam.deps.json"})
                fs::copy_file(bin/"Managed"/file,managed/file);
            auto dll=fs::path(scripts.assembly());
            fs::copy_file(dll,managed/"GameScripts.dll");
            fs::copy_file(dll.parent_path()/"GameScripts.types.json",managed/"GameScripts.types.json");
            if (settings.symbols || settings.game.development) {
                fs::copy_file(bin/"Managed/Lightsteam.pdb",managed/"Lightsteam.pdb");
                fs::copy_file(dll.replace_extension(".pdb"),managed/"GameScripts.pdb");
            }
        }
        auto data = staging / "Game_Data";
        if (stop.stop_requested()) throw std::runtime_error("Build cancelled.");
        Exporter(data, settings.game.compressed).run(settings, data, scripts);
        if (stop.stop_requested()) throw std::runtime_error("Build cancelled.");
        // Keep previous exports intact, including any saves or files the user added.
        auto target = output / settings.game.product;
        for (int i = 2; fs::exists(target); ++i)
            target = output / (settings.game.product + "-" + std::to_string(i));
        // A newly copied executable or runtime DLL can still have an open
        // Windows file handle. Retry only transient sharing/access failures.
        // MoveFileW never replaces a destination created by a concurrent build.
        for (unsigned attempt = 0; !MoveFileW(staging.c_str(), target.c_str()); ++attempt) {
            const DWORD error = GetLastError();
            if (attempt >= 20 || (error != ERROR_SHARING_VIOLATION && error != ERROR_ACCESS_DENIED))
                throw fs::filesystem_error("Cannot publish game", staging, target,
                    std::error_code(static_cast<int>(error), std::system_category()));
            SDL_Delay(50);
        }
        return target / name;
    } catch (...) {
        std::error_code ec;
        fs::remove_all(staging, ec);
        throw;
    }
}

void GameBuilder::launch(const fs::path& exe)
{
    STARTUPINFOW startup{};
    startup.cb = sizeof startup;
    PROCESS_INFORMATION process{};
    const bool verify = SDL_getenv("LIGHTSTEAM_VERIFY_BUILD") != nullptr;
    auto args = L"\"" + exe.wstring() + L"\" --verify-scene";
    if (verify) {
        startup.dwFlags = STARTF_USESHOWWINDOW;
        startup.wShowWindow = SW_HIDE;
    }
    if (!CreateProcessW(exe.c_str(), verify ? args.data() : nullptr, nullptr, nullptr, FALSE, 0, nullptr,
        exe.parent_path().c_str(), &startup, &process))
        throw std::system_error(GetLastError(), std::system_category(), "Failed to launch game");
    CloseHandle(process.hThread);
    if (verify) {
        DWORD code = EXIT_FAILURE;
        auto wait = WaitForSingleObject(process.hProcess, 60000);
        if (wait == WAIT_OBJECT_0) GetExitCodeProcess(process.hProcess, &code);
        else TerminateProcess(process.hProcess, EXIT_FAILURE);
        CloseHandle(process.hProcess);
        if (code != EXIT_SUCCESS) throw std::runtime_error("Exported game verification failed.");
        puts("Build and Run verified");
    } else CloseHandle(process.hProcess);
}

int GameBuilder::commandLine()
{
    auto exe = build(loadSettings());
    printf("Built %s\n", exe.string().c_str());
    return EXIT_SUCCESS;
}
