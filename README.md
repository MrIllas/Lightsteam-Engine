# Lightsteam Engine

A 3D game engine and editor for Windows and macOS, written in C++23. Build scenes in the editor, write gameplay in C#, and export a game that runs without the engine.

**Version** 0.4.1 · **Platforms** Windows x64 and macOS, Vulkan 1.3 · **Licence** [MIT](LICENSE.md)

## Features

- **Editor** with dockable panels for the scene, hierarchy, inspector, asset library and code. Changes can be undone, and deleted assets can be restored.
- **C# gameplay** with a component API, a code editor with completion, and Play, Pause and Tick controls.
- **Physics** with rigid bodies, colliders, joints, character controllers and raycasts, powered by Jolt.
- **Game UI** with canvases, layouts, stylesheets and an editor for menus and HUDs.
- **Vulkan renderer** with clustered Forward+ lighting, shadows, split screen, camera feeds, skyboxes, HLSL shaders and material assets.
- **Asset pipeline** for models, textures, shaders, materials and prefabs.
- **Game export** to a folder that needs neither the editor nor a .NET installation.
- **Ember**, an optional AI assistant that works in the editor with the cloud or local model you choose.

## Quick start

### macOS

Open the repository folder in VS Code. Press **Command-Shift-B** to build, then **F5** to launch the editor with the Microsoft C/C++ extension. See [Building on macOS](docs/macOS.md) for prerequisites, terminal commands and the export test.

### Windows requirements

- Windows 10 or later, x64, with a processor that supports SSE4.2
- A graphics driver with Vulkan 1.3
- Visual Studio 2026 with the C++ tools (v145), C++ ATL and a Windows SDK
- .NET SDK 10 or later
- An internet connection for the first build, which restores NuGet packages

### Windows build

Open `LightsteamEngine.sln`, select **Release** and **x64**, and build. Or use a Developer PowerShell:

```powershell
git clone https://github.com/MrIllas/Lightsteam-Engine.git
cd Lightsteam-Engine
msbuild LightsteamEngine.sln /m /p:Configuration=Release /p:Platform=x64
```

### Run on Windows

```powershell
& "$env:USERPROFILE\Documents\_Lightsteam Engine\Release\x64\Lightsteam Engine.exe"
```

Choose **Create** in the project list, then follow [Your first project](Resources/Docs/Getting-started/First-Project.md). If the build fails, see [Building the engine](docs/Building.md#problems).

## A first script

```csharp
using Lightsteam;

public sealed class Spin : Behaviour
{
    public float speed = 60;

    public override void WorldUpdate()
    {
        transform.Rotate(Vector3.Up * speed * WorldTime.DeltaTime);
    }
}
```

Save it in the `Assets` folder, compile it with **Scripts > Compile Scripts**, add it to an object in the Inspector and press **Play**.

## Documentation

### For making games

The manual is part of the editor under **Help > Docs**, or press **F1** in any window. You can also read it here:

- [Overview](Resources/Docs/Getting-started/Overview.md) and [all topics](Resources/Docs/index.md)
- [C# behaviours](Resources/Docs/Scripting/Behaviours.md) and the [C# API overview](Resources/Docs/Scripting/API-Overview.md)
- [Shaders](Resources/Docs/Assets/Shaders.md) and [materials](Resources/Docs/Assets/Materials.md)
- [Building a game](Resources/Docs/Building/Export.md)
- [Ember](Resources/Docs/Editor/Ember.md)
- [Troubleshooting](Resources/Docs/Troubleshooting/Diagnostics.md)

### For working on the engine

Start at the [engine documentation index](docs/README.md), or go straight to a page:

- [Architecture](docs/Architecture.md): modules, data and the frame
- [Building the engine](docs/Building.md)
- [Rendering](docs/Vulkan.md), [scripting](docs/Scripting.md), [game export](docs/BuildingGames.md) and [Ember](docs/Ember.md) internals
- [Testing](docs/Testing.md)
- [Contributing](CONTRIBUTING.md) and the [changelog](CHANGELOG.md)

## Repository

| Folder | Contents |
| --- | --- |
| `Source` | The engine, editor and player in C++ |
| `Source/External` | Third-party libraries. See [versions and build notes](Source/External/X64-DEPENDENCIES.md). |
| `Managed/Lightsteam` | The C# gameplay API |
| `Managed/Tools` | The script compiler used by the editor |
| `Resources` | The manual, editor defaults, icons and built-in meshes |
| `Licences` | Licences of the third-party libraries |
| `docs` | Documentation for engine developers |

## Author and licence

Lightsteam was started by Robert Recordà i Illas ([MrIllas](https://github.com/MrIllas)) for the third-year *Engine development* course of the Video Game Design and Development degree at UPC CITM.

The engine is available under the [MIT licence](LICENSE.md). Third-party libraries keep their own licences, which are in [Licences](Licences).
