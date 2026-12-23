# Building a Windows game

**File > Build Game** exports the saved project. **Build and Run** (Ctrl+B) also launches the exported player. Choose scenes and the output folder in [Project Settings](../Editor/Project-Settings.md).

## Requirements

Every enabled scene needs a valid camera and resolvable dependencies. Save scenes and source documents before building. Finish any active material edit so it reaches disk. Include custom shaders found only by name under Additional resources. The player targets Windows x64 with Vulkan 1.3, dynamic rendering and presentation support.

The default output location is `Builds`. Numbered folders preserve earlier builds. Distribute the whole export directory. An executable on its own cannot load game data.

## Build options

| Setting | Effect |
| --- | --- |
| Product name | Names the output folder, executable and window. Use a valid Windows filename. |
| Company and version | Recorded in the game manifest. The player supplies the version to SDL. |
| Windowed | Resizable window at the chosen initial size. |
| Borderless | Window without decorations at the chosen size. |
| Fullscreen | Desktop fullscreen at display resolution. |
| Development build | Adds the scene name and frame time to the title. The player binary matches the editor build configuration. |
| Include debug symbols | Copies the matching player PDB. |
| Compress game data | Stores a ZIP archive named `Resources.pak` using DEFLATE where it reduces size. PhysicsFS reads it in place. |
| Additional resources | Includes explicitly selected UUIDs and their dependencies, even when no scene references them. |

## Command line

Run `"Lightsteam Engine.exe" --build-game` with the project directory as the working directory. Import assets in the editor first. The exporter reads saved settings and returns a nonzero exit code on failure.

## Runtime and package layout

```text
My Game/
  My Game.exe
  SDL3.dll  physfs.dll  DevIL.dll  ILU.dll  libpng16.dll  zlib.dll
  Licences/
  Game_Data/
    GameConfig.json
    Resources.pak
```

With compression disabled, `Game_Data` contains the virtual files directly. The package includes `ResourceDatabase.json`, scenes, referenced meshes, materials, compiled shaders, textures and any explicitly included models. Mesh IDs point directly to mesh files. The exporter compiles saved HLSL into SPIR-V with DXC and packages the built-in shaders alongside it. It omits original shader text, source models, metadata, Assimp and the shader compiler. Compression uses classic ZIP with fewer than 65,535 entries and less than 4 GiB total. Use loose files for larger packages. Individual files must be smaller than 2 GiB.

A player launched with `--scene 1` opens the second included scene. [Scene.Load](../API/Scene.md#load) uses the same ordering.

## Projects with C# gameplay

Use **Ctrl+Shift+S** before exporting. All three export paths verify the saved source revision and check script bindings on enabled scenes. Invalid code, missing scripts, incompatible overrides or broken references block publication. Resource fields and collections contribute dependencies. Use Additional resources for UUIDs computed dynamically.

Distribute the generated `Managed` and `DotNet` directories alongside the executable and Game_Data. They remain loose in both packaging modes. The runtime binding map, API configuration and gameplay DLL are required. Development or symbol-enabled builds include portable PDBs. The editor's compiler and C# sources are excluded. See [C# gameplay](../Scripting/Behaviours.md).
