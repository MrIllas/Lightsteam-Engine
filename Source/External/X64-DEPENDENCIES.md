# x64 dependency notes

The project links SDL3 from `SDL/lib/x64` and the other binary dependencies from their `libx64` folders. MathGeoLib and Jolt Physics are compiled from source.

| Dependency | x64 version | Notes |
| --- | --- | --- |
| [nlohmann JSON](https://github.com/nlohmann/json/releases/tag/v3.12.0) | 3.12.0 | Header-only, vendored from `include/nlohmann` into `Nlohmann` |
| [pugixml](https://github.com/zeux/pugixml/releases/tag/v1.16) | 1.16 | Compiled from `PugiXml/src/pugixml.cpp` |
| [SDL3](https://github.com/libsdl-org/SDL/releases/tag/release-3.4.22) | 3.4.22 | Headers and x64 binaries from `SDL3-devel-3.4.22-VC.zip` |
| [SDL3_ttf](https://github.com/libsdl-org/SDL_ttf/releases/tag/release-3.2.2) | 3.2.2 | Text of the game UI. Headers and x64 binaries in `SDL_ttf`. |
| [Clay](https://github.com/nicbarker/clay/tree/v0.14) | 0.14 | Layout of the game UI. Single header. Engine code reaches it through `ClayUtilities.h`. |
| [Dear ImGui](https://github.com/ocornut/imgui/tree/v1.93.1-docking) | 1.93.1 Docking | SDL3 and Vulkan backends from the same tag |
| [ImGuizmo](https://github.com/CedricGuillemet/ImGuizmo/releases/tag/1.10) | 1.10 | Upstream release tag. The header comment uses a separate WIP version. |
| [ImGuiFileDialog](https://github.com/aiekick/ImGuiFileDialog/releases/tag/v0.6.8) | 0.6.8 | Includes bundled dirent and stb headers |
| [ImGuiColorTextEdit](https://github.com/BalazsJako/ImGuiColorTextEdit/tree/ca2f9f1462e3b60e56351bc466acda448c5ea50d) | ca2f9f1 | Pinned upstream commit. The shader window owns Ctrl+S. |
| [Vulkan SDK for Windows](https://vulkan.lunarg.com/sdk/home#windows) | 1.4.370.0 | Vulkan headers, loader import library, SPIR-V headers and SPIRV-Reflect |
| [DirectX Shader Compiler](https://github.com/microsoft/DirectXShaderCompiler) | 1.10.2611.19 | Editor-only HLSL to SPIR-V compilation |
| [Vulkan Memory Allocator](https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator/tree/v3.3.0) | 3.3.0 | Single header. The implementation is compiled in Graphics.cpp. |
| [MathGeoLib](https://github.com/juj/MathGeoLib/tree/v1.5) | 1.5 with local changes | Compiled directly from `MathGeoLib/include`. Preserve the additional geometry methods and MSVC adaptations when merging upstream changes. |
| [Jolt Physics](https://github.com/jrouwe/JoltPhysics/tree/v5.7.0) | 5.7.0 | Unmodified `Jolt` folder from commit cf16769bb0ede9c45d57d06068ff0689e9702f5c. Compiled by `LightsteamJolt.vcxproj`. |
| [Assimp](https://github.com/assimp/assimp/releases/tag/v6.0.6) | 6.0.6 | Import-only (FBX, COLLADA, OBJ). Uses the same zlib.dll as libpng. |
| [PhysicsFS](https://github.com/icculus/physfs/releases/tag/release-3.2.0) | 3.2.0 | `PhysFS/libx64/physfs.dll` and `physfs.lib` |
| DevIL | 1.8.0 | Built with PNG support and without optional JPEG/TIFF/JPEG-2000/MNG/OpenEXR/LCMS formats |
| [libpng](https://github.com/pnggroup/libpng/tree/v1.6.59) / [zlib](https://github.com/madler/zlib/tree/v1.4) | 1.6.59 / 1.4 | DevIL.dll loads libpng16.dll, which loads zlib.dll |

All binaries above are 64-bit (PE `x64`). The MSBuild target `CopyX64Runtime` copies the required x64 DLLs into `%USERPROFILE%\Documents\_Lightsteam Engine\<Configuration>\x64` after each x64 build.

DevIL was built with the engine's supported texture formats (DDS, PNG, and TGA). Assimp was built without exporters or unused importers to keep the port's library footprint small.

## Updating the editor libraries

Keep the SDL3 VC package's `include/SDL3` headers and matching `lib/x64/SDL3.dll` and `SDL3.lib` together. The editor and player entry points in `Main.cpp` and `PlayerMain.cpp` each include `SDL3/SDL_main.h`. The project includes `External/SDL/include` and `External/ImGui` directly for upstream headers. Copy Dear ImGui's top-level sources, headers and `misc` directory, then place the backend files `imgui_impl_sdl3.*` and `imgui_impl_vulkan.*` alongside `imgui.h`. Use the docking tag for multi-viewport support. Lightsteam installs its own viewport callbacks in ImGuiVulkanUtilities.cpp. Presentation.cpp resets the acquire index on rebuild and uses the acquired image index for signal and presentation wait semaphores (VUID 00067).

Copy ImGuizmo's `src` contents into `ImGuizmo`, ImGuiFileDialog's sources, config, dirent and stb into `ImGuiFileDialog`, and the two `TextEditor` files into `ImGuiColorTextEdit`. Refresh the matching licenses. Verify the scene dialog, shader editing and gizmos when switching ImGui versions.

## Updating Jolt Physics

Replace `Jolt` with the `Jolt` folder of the new release and copy the release's `LICENSE` into `Licences/Jolt`. Do not edit the vendored files. `LightsteamJolt.vcxproj` lists every source file, so add new ones and remove deleted ones there.

Jolt and the engine must be compiled with the same `JPH_` definitions. `Lightsteam.props` sets them for every project: `JPH_USE_SSE4_2` in all configurations and `JPH_DEBUG` in Debug. SSE4.2 is also the oldest processor the engine supports. Engine code reaches Jolt through `JoltUtilities` and the `Physics*` files in `Source`.

## Rebuilding Assimp

Build zlib first as described below. Use its installation prefix (including headers and zlib.lib) as `ZLIB_ROOT`. From the extracted Assimp release root, run these PowerShell commands with the two staging paths set to absolute paths.

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 "-DCMAKE_INSTALL_PREFIX=$assimpStage" `
  "-DZLIB_ROOT=$zlibStage" -DASSIMP_BUILD_ZLIB=OFF -DBUILD_SHARED_LIBS=ON "-DLIBRARY_SUFFIX:STRING=" `
  -DASSIMP_NO_EXPORT=ON -DASSIMP_BUILD_ALL_IMPORTERS_BY_DEFAULT=OFF -DASSIMP_BUILD_FBX_IMPORTER=ON `
  -DASSIMP_BUILD_COLLADA_IMPORTER=ON -DASSIMP_BUILD_OBJ_IMPORTER=ON -DASSIMP_BUILD_TESTS=OFF `
  -DASSIMP_BUILD_ASSIMP_TOOLS=OFF -DASSIMP_INSTALL_PDB=OFF
cmake --build build --config Release --target install --parallel 6
```

Copy the installed `include/assimp` tree into `Assimp/include/assimp` and the matching `bin/assimp.dll` and `lib/assimp.lib` into `Assimp/libx64`. Both project configurations define `ASSIMP_DLL`. The runtime copy target supplies `zlib.dll` from `DevIL/libx64`.

## Vulkan dependencies

The build uses the files in `Vulkan`. To refresh them together from the Windows x64 SDK, copy the C headers in `Include/vulkan` and `Include/vk_video`, and `spirv/unified1/spirv.h` into `Vulkan/include`. Place the matching SPIRV-Reflect C source and header in that same directory. The project defines `SPIRV_REFLECT_USE_SYSTEM_SPIRV_H` for reflection. Copy `Lib/vulkan-1.lib` into `Vulkan/libx64`. Keep the matching license notices in `Licences/Vulkan`. VMA includes its MIT notice in `vk_mem_alloc.h`.

Keep `DXC/include/dxcapi.h`, `DXC/libx64/dxcompiler.lib` and `DXC/libx64/dxcompiler.dll` from the same x64 release. Keep its notices under `Licences/DXC`. The editor stages the DLL beside its executable. Exported games load compiled shader programs without the compiler.

Use the system Vulkan loader provided with the graphics driver. Only the validation runs need the Khronos validation layer. See [Vulkan validation](../../docs/Vulkan.md) for the commands.

## Rebuilding PhysicsFS

Use CMake with the Visual Studio 17 2022 generator, `-A x64`, a temporary `CMAKE_INSTALL_PREFIX` and `-DPHYSFS_BUILD_STATIC=OFF -DPHYSFS_BUILD_TEST=OFF -DPHYSFS_BUILD_DOCS=OFF`. Build with `--config Release --target install`. Copy the DLL and import library into `PhysFS/libx64` and copy `include/physfs.h` into `PhysFS/include`.

## Rebuilding the texture libraries

Use the linked tags and [DevIL v1.8.0](https://github.com/DentonW/DevIL/tree/v1.8.0) in temporary source directories. Use CMake 3.28 with the Visual Studio 17 2022 generator, `-A x64`, separate build directories and a common empty staging directory for both `CMAKE_INSTALL_PREFIX` and `CMAKE_PREFIX_PATH`. Run each build with `--config Release --target install` before configuring the next.

1. Append `set_target_properties(zlib PROPERTIES OUTPUT_NAME zlib)` to zlib's top-level CMakeLists.txt to preserve the DLL name. Configure with `-DZLIB_BUILD_TESTING=OFF -DZLIB_BUILD_STATIC=OFF`.
2. Configure libpng with `-DPNG_STATIC=OFF -DPNG_TESTS=OFF -DPNG_TOOLS=OFF`. Check that it found the staged zlib.
3. In DevIL's `DevIL/src-*/msvc/*.rc` files, replace `afxres.h` with the SDK's `winres.h` for builds without MFC. Configure the `DevIL` subdirectory with `-DBUILD_SHARED_LIBS=ON -DIL_NO_PNG=OFF -DIL_NO_TIF=ON -DIL_NO_JPG=ON -DIL_NO_JP2=ON -DIL_NO_EXR=ON -DIL_NO_MNG=ON -DIL_NO_LCMS=ON`. Verify both staged versions in the configure log.
4. Copy DevIL.dll, ILU.dll, libpng16.dll and zlib.dll from the staging bin directory and DevIL.lib and ILU.lib from the staging lib directory into `DevIL/libx64`. The engine excludes ILUT from deployment because it loads the legacy graphics libraries. Keep the zlib and libpng notices in `Licences/DevIL` current.
