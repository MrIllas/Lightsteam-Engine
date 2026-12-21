#include "Globals.h"
#include "ScriptRuntime.h"
#include <hostfxr.h>
#include <coreclr_delegates.h>
#include <memory>

namespace Scripts {
using Entry = char* (__cdecl*)(const char*, const char* (__cdecl*)(const char*));
const char* __cdecl dispatch(const char* request) noexcept;

static Entry initialize()
{
    auto base = GameFiles::binaries();
    auto root = base / "DotNet";
    auto managed = base / "Managed";
    auto host = LoadLibraryW((root / "host/fxr/10.0.16/hostfxr.dll").c_str());
    if (!host) throw std::runtime_error("Missing app-local .NET 10.0.16 hostfxr.dll");
    auto init = reinterpret_cast<hostfxr_initialize_for_runtime_config_fn>(GetProcAddress(host, "hostfxr_initialize_for_runtime_config"));
    auto get = reinterpret_cast<hostfxr_get_runtime_delegate_fn>(GetProcAddress(host, "hostfxr_get_runtime_delegate"));
    auto close = reinterpret_cast<hostfxr_close_fn>(GetProcAddress(host, "hostfxr_close"));
    hostfxr_handle context = nullptr;
    hostfxr_initialize_parameters args{sizeof(args), nullptr, root.c_str()};
    if (!init || !get || !close || init((managed / "Lightsteam.runtimeconfig.json").c_str(), &args, &context) < 0)
        throw std::runtime_error("Cannot initialize " + root.string());
    load_assembly_and_get_function_pointer_fn load = nullptr;
    auto status = get(context, hdt_load_assembly_and_get_function_pointer, reinterpret_cast<void**>(&load));
    close(context);
    Entry entry = nullptr;
    if (status || !load || load((managed / "Lightsteam.dll").c_str(), L"Lightsteam.NativeBridge, Lightsteam",
        L"Invoke", UNMANAGEDCALLERSONLY_METHOD, nullptr, reinterpret_cast<void**>(&entry)) || !entry)
        throw std::runtime_error("Cannot load Lightsteam.NativeBridge");
    wchar_t path[32768]{};
    GetModuleFileNameW(GetModuleHandleW(L"coreclr.dll"), path, 32768);
    if (!std::filesystem::equivalent(path, root / "shared/Microsoft.NETCore.App/10.0.16/coreclr.dll"))
        throw std::runtime_error("Unexpected CoreCLR location");
    fprintf(stderr, "CoreCLR %ls\n", path);
    return entry;
}

Json invoke(const Json& request)
{
    static Entry entry = initialize();
    std::unique_ptr<char, decltype(&CoTaskMemFree)> reply(entry(request.dump().c_str(), dispatch), CoTaskMemFree);
    if (!reply) throw std::runtime_error("Managed bridge returned no response");
    auto result = Json::parse(reply.get());
    if (result.contains("exception")) throw std::runtime_error(result.at("exception").get<std::string>());
    return result;
}
}
