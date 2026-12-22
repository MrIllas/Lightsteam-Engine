# Building a Windows game

## First export

1. Build the solution for **Release x64** and launch the Project Manager with `Run-x64.bat`. Create a project or select an existing one and choose **Edit**.
2. Position the camera so your objects appear in the Game view. New projects include a main camera. For scenes with more than one camera, select the main camera in Configuration > Game.
3. Save your materials and shaders. Use **File > Save Scene As** to save each scene under `Project/Scenes`. **Save Scene** updates the open file.
4. Open **View > Settings > Project Settings**. Set the product name and optional Windows `.ico` file under **Player**. Choose the window mode, resolution and VSync under **Display**. Completed edits save automatically to `BuildSettings.json` in the project directory.
5. Select **Build Settings** in the sidebar. **File > Build Settings** and **Ctrl+Shift+B** open this category directly. Choose **Add Open Scene** or **Add Scene**, then use **Up** and **Down** to order the list. The first checked scene starts the game. Choose an output folder.
6. Choose **Build** or **Build and Run**. Both save settings and export the last saved scene and material files. **Show in Explorer** opens the result. Later builds get numbered folders to preserve previous exports.
7. Distribute the entire export folder. The destination machine needs a Windows x64 Vulkan 1.3 driver with dynamic rendering and presentation support.

The editor also exposes **File > Build Game** and **File > Build and Run** (**Ctrl+B**). A build runs synchronously. Missing dependencies, broken scene hierarchies, shader compilation errors and missing main cameras appear in Build Settings and the console. Failed builds discard the temporary export.

Keep your project files backed up, including `project.lightsteam`, `BuildSettings.json`, `Project/Scenes`, `Project/Materials`, source assets and asset metadata. The exported startup scene comes from the ordered build list.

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

## Automation

Run the following PowerShell commands from the repository root, replacing the example project path with the folder containing `project.lightsteam`. The command-line exporter reads the working directory's saved settings, metadata and imported project. Open the editor first to import new assets.

```powershell
$editor = Resolve-Path "$env:USERPROFILE\Documents\_Lightsteam Engine\Release\x64\Lightsteam Engine.exe"
Push-Location -LiteralPath 'C:\Projects\My Game'
try {
    & $editor.Path --build-game | Out-Host
    if ($LASTEXITCODE -ne 0) { throw 'Game export failed' }
} finally {
    Pop-Location
}
```

A minimal `BuildSettings.json` looks like this.

```json
{
  "game": {
    "product": "My Game",
    "scenes": ["Project/Scenes/Main.sc", "Project/Scenes/Level.sc"],
    "compressed": true
  },
  "output": "Builds",
  "disabledScenes": [],
  "include": []
}
```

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

With compression disabled, `Game_Data` contains the virtual files directly. The package includes `ResourceDatabase.json`, scenes, referenced meshes, materials, compiled shaders, textures and any explicitly included models. Mesh IDs point directly to mesh files. The exporter compiles saved GLSL into SPIR-V, including the built-in base shader. It omits original shader text, source models, metadata, Assimp and the shader compiler. Compression uses classic ZIP with fewer than 65,535 entries and less than 4 GiB total. Use loose files for larger packages. Individual files must be smaller than 2 GiB.

The solution builds `LightsteamCore.lib`, `LightsteamPlayer.exe` and the existing `Lightsteam Engine.exe`. The player resolves data relative to its executable, mounts the selected data source read-only, registers resources by UUID, loads the startup scene and starts game time. It uses the native SDL window and a Vulkan blit of the game camera. Shared rendering and component code still uses some ImGui helpers. The player creates no editor windows or ImGui context.

Native gameplay code can call `ModuleScene::RequestBuildScene(index)` to switch scenes before the next update. Indices start at zero and skip unchecked scenes. Launching the game with `--scene 1` starts the second included scene. C# behaviours can call `Scene.Load(1)` or `Scene.Load("Level")` to queue a scene switch. Check the enabled scenes in Project Settings > Build Settings before entering Play.

## Projects with C# gameplay

Use **Scripts > Save All** before exporting. All three export paths verify the saved source revision and check script bindings on enabled scenes. Invalid code, missing scripts, incompatible overrides or broken references block publication. Resource fields and collections contribute dependencies. Use Additional resources for UUIDs computed dynamically.

Distribute the generated `Managed` and `DotNet` directories alongside the executable and Game_Data. They remain loose in both packaging modes. The runtime binding map, API configuration and gameplay DLL are required. Development or symbol-enabled builds include portable PDBs. The editor's compiler and C# sources are excluded. See [C# gameplay](Scripting.md).

## Regression checks

With the Vulkan validation layer available, run `.\Validate-Vulkan.ps1 -GameBuild` after a Release build. Use `-LayerPath` for an unpacked SDK. This creates a fresh BakerHouse fixture, then calls `Validate-GameBuild.ps1` with that fixture. To exercise Debug, build Debug x64 and run `.\Validate-GameBuild.ps1 -Fixture '<VulkanTest directory>' -Configuration Debug`.

The checks compare loose and archived file hashes, exercise asset inclusion and exclusion, reject missing dependencies and cameras, verify both players from an unrelated working directory, and simulate the two editor shortcuts. The player accepts `--smoke` to cycle through all scenes and resize a windowed game. Use `--verify-scene` to additionally require nonuniform camera pixels in every scene. The test scripts keep their isolated projects and logs in separate folders beside the editor executable.
