# Building a game

To publish or share your game, export it on the target platform. Windows exports a folder with an x64 executable and its libraries. macOS exports an app for the Mac architecture used to build the editor. Each export includes the runtime for your scripts. Players do not need to install Lightsteam or .NET.

## Export

1. Save your scenes, scripts, shaders and materials. The export uses the saved files.
2. Open **File > Build Settings** (**Ctrl+Shift+B**) and check **Scenes in build**. The first ticked scene starts the game.
3. Set the name and icon under **Player** and the window under **Display**.
4. Choose **Build**, or **Build and Run** (**Ctrl+B**) to start the game afterwards. Open the output folder with **Show in Explorer** on Windows or **Show in Finder** on macOS.

If the open scene has unsaved changes and is enabled in **Scenes in build**, the editor
opens the **Unsaved scene** dialog. **Save** writes the scene and continues the build.
**Cancel** keeps your edits and stops the build. If saving fails, the game is neither
built nor launched. Scenes outside the build list and unchecked scenes skip this dialog.

The default output folder is `Builds` in the project. A new build never replaces an old one: it goes to `My Game-2`, `My Game-3` and so on.

On Windows, share the whole folder. The executable alone cannot load the game data.

On macOS, open the **.app** in Finder to test it. Keep the bundle intact. Signing and notarization for distribution are separate from the editor build.

## What the editor checks

A build stops with a message in [Project Settings](../Editor/Project-Settings.md) and the [Console](../Editor/Console.md) when:

- an enabled scene has no active main camera. A scene without any main camera passes if it has an active **Overlay** [Canvas](../Editor/Game-UI.md#choose-a-canvas), such as a menu.
- a script does not compile or is missing
- a scene, material, shader or prefab refers to an asset that no longer exists
- two enabled scenes have the same file name

A failed build leaves no files behind.

## Which assets are included

The export follows references from the enabled scenes: meshes, textures, materials, shaders, prefabs and the fields of your scripts. A Canvas brings its stylesheets, fonts and images. The built-in primitives and shaders are always included.

If a script finds an asset by ID or name, nothing refers to it. Add it to **Additional resources**, or [Shader.Find](../API/Shader.md#find) and similar calls return null in the exported game.

## Build options

| Setting | Effect |
| --- | --- |
| Product name | Names the folder, the executable and the window. Use a valid Windows filename of up to 120 characters. |
| Company, Version | Stored with the game. Scripts can read the version with [Application.Version](../API/Application.md#version). |
| Application icon | Use an `.ico` file on Windows. The Mac editor accepts `.icns`, `.png` and `.ico` files. |
| Resolution | Initial size of the window. |
| Window mode | **Windowed** can be resized. **Borderless** has no frame. **Fullscreen** uses the resolution of the desktop. |
| VSync | Matches the frame rate to the display. |
| Development build | Shows the scene name and frame time in the title and includes script debug symbols. |
| Include debug symbols | Includes script symbols and, on Windows, the player PDB. |
| Compress game data | Stores the data in one `Resources.pak` file. Turn it off if the data is larger than 4 GiB or has more than 65,534 files. |
| Additional resources | Assets to include even when nothing refers to them. |

## Command line

Run the editor with `--build-game` and the project folder as the working directory. It uses the saved settings and returns a nonzero exit code when the build fails. Import new assets in the editor first.

```powershell
Set-Location "C:\Projects\My Game"
& "C:\Lightsteam\Lightsteam Engine.exe" --build-game | Out-Host
```

Start an exported game with `--scene 1` to open the second included scene. [Scene.Load](../API/Scene.md#load) uses the same numbers.

## macOS app

Inside the export folder, `My Game.app` contains the player under `Contents/MacOS`, the SDL frameworks and MoltenVK under `Contents/Frameworks`, and the game data and licences under `Contents/Resources`. Games with scripts also have `Managed` and `DotNet` in the resources folder.

## Windows export folder

```text
My Game/
  My Game.exe
  SDL3.dll  SDL3_ttf.dll  physfs.dll  DevIL.dll  ILU.dll  libpng16.dll  zlib.dll
  Roboto-Medium.ttf
  Licences/
  DotNet/          C# runtime, only with scripts
  Managed/         Your compiled scripts, only with scripts
  Game_Data/
    GameConfig.json
    Resources.pak
```

Without compression, `Game_Data` holds the separate files. The export contains compiled scripts and shaders, never their source code. Keep the `Licences` folder: it holds the notices of the libraries inside your game.

[Project Settings](../Editor/Project-Settings.md) · [C# behaviours](../Scripting/Behaviours.md) · [Troubleshooting](../Troubleshooting/Diagnostics.md)
