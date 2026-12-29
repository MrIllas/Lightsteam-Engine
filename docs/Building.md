# Building the engine

## Requirements

| Tool | Details |
| --- | --- |
| Visual Studio 2026 | Desktop development with C++, the v145 toolset, C++ ATL and a Windows SDK |
| .NET SDK 10 or later | Must be able to target `net10.0` |
| NuGet | The first build downloads the .NET runtime files and the Roslyn compiler |
| Graphics driver | Vulkan 1.3, only to run the editor |

All C++ libraries are in the repository. You do not need the Vulkan SDK. Versions are in the [dependency notes](../Source/External/X64-DEPENDENCIES.md).

## Build

Open `LightsteamEngine.sln` in Visual Studio, or run this from a Developer PowerShell in the repository root:

```powershell
msbuild LightsteamEngine.sln /m /p:Configuration=Release /p:Platform=x64
```

The configurations are `Debug` and `Release`. The only platform is `x64`.

## Projects

| Project | Output | Purpose |
| --- | --- | --- |
| LightsteamJolt | Static library | Jolt Physics |
| LightsteamCore | Static library | Everything that the editor and exported games share. Also builds the C# projects. |
| LightsteamPlayer, LightsteamPlayer.RayTracing, LightsteamPlayer.Polyx | `LightsteamPlayer.Rasterized.exe`, `LightsteamPlayer.RayTracing.exe`, `LightsteamPlayer.Polyx.exe` | The editor build produces all three. Build one player project directly to link just that player. Each export copies the selected player. |
| LightsteamEngine | `Lightsteam Engine.exe` | The editor |

## Output

The build writes outside the repository:

```text
%USERPROFILE%\Documents\_Lightsteam Engine\
  Release\x64\          Executables, DLLs and everything they need
    Managed\            C# API
    ScriptTools\        Script compiler, editor only
    DotNet\             Private .NET runtime
    Resources\          Manual, icons and editor defaults
    Licences\
  obj\                  Intermediate files
```

The build copies `Resources` beside the editor, so changes to the manual need a build and a restart. The copy does not remove files that you deleted from the repository.

## Problems

| Problem | Solution |
| --- | --- |
| The v145 toolset or ATL is missing | Add them in the Visual Studio Installer |
| `net10.0` is not supported | Install .NET SDK 10 or later |
| NuGet packages cannot be restored | Connect to the internet for the first build |
| The linker cannot write the executable | Close the editor and any running player |
| The editor does not start | Update the graphics driver and check that it supports Vulkan 1.3 |

[Architecture](Architecture.md) · [Testing](Testing.md) · [Contributing](../CONTRIBUTING.md)
