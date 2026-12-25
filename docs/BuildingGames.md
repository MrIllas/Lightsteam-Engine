# Game export internals

How `GameBuilder.cpp` turns a project into a game. To export a game, read [Building a Windows game](../Resources/Docs/Building/Export.md) instead.

## Steps

1. Check the settings and choose a free output folder: `My Game`, `My Game-2` and so on.
2. Verify that the scripts are saved and compile.
3. Copy the player and its DLLs into a temporary folder and set the icon. For scripted games, add `Managed` and `DotNet`.
4. Read each enabled scene, update its prefabs, check it and collect the assets it uses.
5. Follow references in materials, models, prefabs and script fields. Add the selected additional resources.
6. Compile the saved shaders to SPIR-V and write the game data.
7. Rename the folder to its final name.

An error at any step removes the temporary folder.

## Game data

`Game_Data` contains `GameConfig.json` and either `Resources.pak` or the same files loose.

- `Resources.pak` is an ordinary ZIP file. It must stay below 4 GiB and 65,535 entries. A single file must be smaller than 2 GiB.
- `ResourceDatabase.json` maps UUIDs to files.
- `GameConfig.json` holds the settings, the scene list and `shaderRequirements` with the uniform size and texture count of each shader.

The package has no source models, shader text, C# code, `.meta` files or compilers.

## Project settings file

The editor saves the settings to `BuildSettings.json` in the project. Missing values use their defaults.

```json
{
  "game": {
    "product": "My Game",
    "scenes": ["Assets/Scenes/Main.sc", "Assets/Scenes/Level.sc"],
    "compressed": true
  },
  "output": "Builds",
  "disabledScenes": [],
  "include": []
}
```

## Player

`LightsteamPlayer.exe` is copied and renamed. It finds `Game_Data` next to itself, opens the data as read-only and loads the first scene. It copies the camera image straight to the window, and uses ImGui only for game gizmos.

| Option | Effect |
| --- | --- |
| `--scene N` | Starts with scene number N |
| `--smoke` | Opens every scene for a short time and exits |
| `--verify-scene` | Like `--smoke`, and fails if an image has only one color |
| `--script-test` | Used by the script test |

[Rendering](Vulkan.md) · [Testing](Testing.md)
