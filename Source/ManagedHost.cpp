#include "Globals.h"
#include "ScriptRuntime.h"
#include "ScriptAPI.h"
#include <hostfxr.h>
#include <coreclr_delegates.h>
#include <memory>
#ifndef _WIN32
#include <dlfcn.h>
#define HOST_STRING(x) x
#else
#define HOST_STRING(x) L##x
#endif

namespace Scripts
{
#ifndef _WIN32
	// Marshal.StringToCoTaskMemUTF8 uses the C allocator on Unix.
	static void CoTaskMemFree(void* ptr) { std::free(ptr); }
#endif
	using Entry = char*(__cdecl*)(const char*, const Api*, Frame*);

	static Entry Initialize()
	{
		auto base = GameFiles::Binaries();
		auto root = base / "DotNet";
		auto managed = base / "Managed";
#ifdef _WIN32
		auto host = LoadLibraryW((root / "host/fxr/10.0.16/hostfxr.dll").c_str());
		if (!host) throw std::runtime_error("Missing app-local .NET 10.0.16 hostfxr.dll");
		auto init = reinterpret_cast<hostfxr_initialize_for_runtime_config_fn>(GetProcAddress(host, "hostfxr_initialize_for_runtime_config"));
		auto get = reinterpret_cast<hostfxr_get_runtime_delegate_fn>(GetProcAddress(host, "hostfxr_get_runtime_delegate"));
		auto close = reinterpret_cast<hostfxr_close_fn>(GetProcAddress(host, "hostfxr_close"));
#else
		auto host = dlopen((root / "host/fxr/10.0.16/libhostfxr.dylib").c_str(), RTLD_NOW | RTLD_LOCAL);
		if (!host) throw std::runtime_error(dlerror());
		auto init = reinterpret_cast<hostfxr_initialize_for_runtime_config_fn>(dlsym(host, "hostfxr_initialize_for_runtime_config"));
		auto get = reinterpret_cast<hostfxr_get_runtime_delegate_fn>(dlsym(host, "hostfxr_get_runtime_delegate"));
		auto close = reinterpret_cast<hostfxr_close_fn>(dlsym(host, "hostfxr_close"));
#endif
		hostfxr_handle context = nullptr;
		hostfxr_initialize_parameters args{sizeof(args), nullptr, root.c_str()};
		if (!init || !get || !close || init((managed / "Lightsteam.runtimeconfig.json").c_str(), &args, &context) < 0)
		{
			throw std::runtime_error("Cannot initialize " + root.string());
		}
		load_assembly_and_get_function_pointer_fn load = nullptr;
		auto status = get(context, hdt_load_assembly_and_get_function_pointer, reinterpret_cast<void**>(&load));
		close(context);
		Entry entry = nullptr;
		if (status || !load || load((managed / "Lightsteam.dll").c_str(), HOST_STRING("Lightsteam.NativeBridge, Lightsteam"), HOST_STRING("InvokeV2"), UNMANAGEDCALLERSONLY_METHOD, nullptr, reinterpret_cast<void**>(&entry)) || !entry)
		{
			throw std::runtime_error("Cannot load Lightsteam.NativeBridge");
		}
#ifdef _WIN32
		wchar_t path[32768]{};
		GetModuleFileNameW(GetModuleHandleW(L"coreclr.dll"), path, 32768);
		if (!std::filesystem::equivalent(path, root / "shared/Microsoft.NETCore.App/10.0.16/coreclr.dll"))
		{
			throw std::runtime_error("Unexpected CoreCLR location");
		}
		fprintf(stderr, "CoreCLR %ls\n", path);
#else
		auto core = root / "shared/Microsoft.NETCore.App/10.0.16/libcoreclr.dylib";
		auto loaded = dlopen(core.c_str(), RTLD_NOLOAD | RTLD_NOW);
		if (!loaded) throw std::runtime_error("Unexpected CoreCLR location");
		dlclose(loaded);
#endif
		return entry;
	}

	static Entry Bridge()
	{
		static Entry entry = Initialize();
		return entry;
	}

	bool RunFrame(Frame& frame)
	{
		std::unique_ptr<char, decltype(&CoTaskMemFree)> error(Bridge()(nullptr, &api, &frame), CoTaskMemFree);
		if (error) throw std::runtime_error(error.get());
		return frame.gameGizmos != 0;
	}

	Json Invoke(const Json& request)
	{
		std::unique_ptr<char, decltype(&CoTaskMemFree)> reply(Bridge()(request.dump().c_str(), &api, nullptr), CoTaskMemFree);
		if (!reply) throw std::runtime_error("Managed bridge returned no response");
		auto result = Json::parse(reply.get());
		if (result.contains("exception")) throw std::runtime_error(result.at("exception").get<std::string>());
		return result;
	}
}
