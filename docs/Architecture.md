# Architecture

Lightsteam has an editor and a player that share one core library. The editor adds windows, importers and compilers. The player only runs an exported game.

```mermaid
graph TD
    Editor["Lightsteam Engine.exe<br/>editor windows, importers, compilers, Ember"]
    Player["One specialized player<br/>per exported game"]
    Core["LightsteamCore<br/>modules, scene, renderer, physics, script host"]
    Jolt["LightsteamJolt"]
    Api["Lightsteam.dll<br/>C# gameplay API"]
    Scripts["GameScripts.dll<br/>scripts of the project"]
    Tools["Managed/Tools<br/>Roslyn compiler"]
    Editor --> Core
    Player --> Core
    Core --> Jolt
    Core <--> Api
    Scripts --> Api
    Editor --> Tools
    Tools -->|compiles| Scripts
```

## Application and modules

`Application` owns the modules and runs the main loop. Each [Module](../Source/Module.h) handles one area and has the same lifecycle:

1. `Init` for every module, then `Start` for every module.
2. Each frame: `PreUpdate` for every module, then `Update`, then `PostUpdate`.
3. `CleanUp` in reverse order.

The modules run in this order:

| Module | Responsibility |
| --- | --- |
| `ModuleNativeWindow` | SDL window |
| `ModuleInput` | Keyboard, mouse and dropped files |
| `ModuleFileSystem` | Files, import and `.meta` data |
| `ModuleResources` | Loaded assets, found by UUID |
| `ModuleCamera3D` | Editor camera and list of game cameras |
| `ModuleEditor` | Editor windows and Ember. Missing in the player. |
| `ModuleEvolveEmber` | Evolve Ember window and its Library root. Added with the editor. |
| `ModuleScene` | Object tree, Play and simulation |
| `ModuleRenderer3D` | Drawing and presentation |
| `ModuleUI` | Layout, input and drawing of the game UI. The scene and the renderer call it during their own update. |

The editor passes factories for `ModuleEditor` and its editor-only modules such as `ModuleEvolveEmber` to `Application`. The player passes none and gives a `GameConfig` instead, so `app->game` tells whether an exported game is running.

After the modules, the frame limiter waits for the next frame. Its default is 60 frames per second.

## Library roots and access

`Assets` and `Packages` are core Library roots. A module can add one fixed root by overriding `Module::GetLibraryRoot()`, and `ModuleFileSystem` registers it before the modules start. `ModuleEvolveEmber` adds `Evolve Ember`.

`FileSystemProperties` owns the root folders. `Roots()` includes every root and `AssetRoots()` excludes `Packages`.
Callers borrow folder pointers. Use `LibraryFiles::FindFolder()` to resolve a saved path again after a reload.

Every `ProjectFolder` has `FolderAccess` flags for user read, user write, AI read and AI write. Children inherit the flags of their parent. `Assets` allows everything, `Packages` allows read only, and `Evolve Ember` allows user read and write only. Files in module roots work as project assets for resources, scripts, scenes, history and export.

AI tools and prompts use the AI flags. Folders without AI read or write are hidden from AI listings and rejected by AI path checks.

## Scene, objects and components

A scene is a tree of `GameObject`. Each object has a UUID, a layer and components. A `.sc` file stores the tree as JSON under `GameObjects`.

Component and resource types have fixed numbers, because project files store them:

| Components | Resources |
| --- | --- |
| 1 Transform, 2 Mesh Renderer, 4 Camera, 6 Script, 7 Colliders, 8 Light, 9 Rigidbody, 10 Character Controller, 11 Joints, 12 to 46 game UI, from Canvas to List View (`ComponentUI.h`) | 0 Texture, 1 Mesh, 2 Model, 3 Scene, 4 Shader, 5 Material, 7 Script, 8 Markdown, 9 Text, 10 JSON, 11 Prefab, 12 Skybox, 13 Render Texture, 14 UI Style, 15 UI Theme, 16 UI Animation, 17 UI Font, 18 UI Atlas |

Component numbers 3 and 5 belong to old material and texture components that can still appear in saved files. Do not reuse them.

### Play

Play works on a copy, which is why Stop can discard every change:

1. The scene is saved to memory.
2. Prefab instances are updated and their links removed.
3. `SceneFormat::Validate` checks the result.
4. The copy becomes the running scene. The original tree waits.
5. Stop destroys the copy and brings the original back.

### One frame of gameplay

`ModuleScene` runs the game before the renderer collects meshes:

1. New behaviours get `Awake`, `OnEnable` and `Start`.
2. Events of the game UI reach their handlers.
3. For each physics step: `FixedUpdate`, simulation, contact callbacks.
4. Body positions are interpolated for drawing.
5. `Update`. If world time advances, `WorldUpdate` and `WorldLateUpdate` follow. Then `LateUpdate`.
6. Destroyed objects are removed and changes are sent to the scene.

A physics step is 1/60 second. A frame counts at most 0.1 seconds and runs at most 8 steps. If a script draws game gizmos, the game runs after the input of the Game window is known, so that a handle can take the click.

## Assets

Every file in `Assets` has a `.meta` file with its UUID. Scenes and materials refer to that UUID, never to a path, so files can be moved.

| Source | Imported file in `Project/` | Tool |
| --- | --- | --- |
| Models | `.mdl` for the model, `.mh` for each mesh | Assimp |
| Textures | `.dds` | DevIL |
| Shaders | `.lssbin` with SPIR-V and property data | DXC |
| Scripts | `GameScripts.dll` with type data | Roslyn |

`ModuleResources` counts the users of each asset and releases it when none are left.

## Projects

A project is a folder with a `project.lightsteam` file. The editor keeps the list of projects and its own preferences in `%APPDATA%\Lightsteam\Engine`. A new project is built in a temporary folder and renamed at the end, so a failure leaves nothing half-finished.

## Physics

`PhysicsWorld.cpp` creates a Jolt world when Play starts. The other `Physics*.cpp` files handle shapes, joints, characters, contacts, casts and script commands. `JoltUtilities` converts between engine and Jolt types.

- Bodies follow their object's transform, and dynamic bodies write it back after each step.
- A Jolt layer combines the layer of the object with one bit for moving bodies and one for bodies whose colliders have different layers.
- The world holds up to 65,536 bodies, 65,536 body pairs and 20,480 contacts.
- Raycasts can also test the triangles of rendered meshes (`MeshQueries`).

## Editor services

[Authoring::Project](../Source/Authoring.h) is the service for changing a project: documents, compilation, script fields, scene files, Play and builds. Windows, Ember and tests all use it, so they follow the same rules. See [Scripting](Scripting.md#authoring-services).

`ProjectHistory` records changes for undo, and moves deleted files to `.lightsteam/Trash`.

## Design decisions

### One core for editor and player

- **Decision**: the editor is an optional module on top of `LightsteamCore`.
- **Why**: a game behaves the same in the editor and after export.
- **Cost**: core code can never assume that the editor exists.

### C# in a private .NET runtime

- **Decision**: the engine hosts its own copy of .NET and loads scripts in an assembly context that can be unloaded.
- **Why**: scripts reload without a restart, and players install nothing.
- **Cost**: exports with scripts are larger, and scripts must release events and threads or the old code stays in memory.

### Play on a copy

- **Decision**: Play rebuilds the scene from its saved form.
- **Why**: Stop is always exact, and Play uses the same loading code as an exported game.
- **Cost**: entering Play takes longer in large scenes.

### Forward rendering

Surface shaders use a clustered forward renderer. Opaque and transparent surfaces share the same conservative light lists. Custom vertex and fragment shaders can keep the earlier 32-light interface. Dense clusters can fall back to evaluating the full visible list. Shadow maps and style-specific camera layers add passes when requested. See [Rendering internals](Vulkan.md).

### Ember uses editor commands

- **Decision**: the AI model can only propose commands, which the editor checks and runs.
- **Why**: permissions, approvals and undo work for every model and provider.
- **Cost**: every new ability needs a command. See [Ember](Ember.md).

### Rendering pipelines and graphics profiles

`GraphicsSettings` holds the chosen pipeline and its named profiles. Each project uses Rasterized, Ray-tracing or Polyx. The editor keeps all implementations and applies pipeline changes after a restart. The player runs one pipeline and selects among its exported profiles without restarting.

The three player targets share the core and runtime libraries. Each target specializes the pipeline dispatcher, Vulkan backend, settings readers, shader support and player bindings. The linker takes the selected pipeline from the core library. The editor can dispatch to all three. See [Render pipelines](Vulkan.md#render-pipelines).

## Where to find things

| To change | Look in |
| --- | --- |
| A window | `Source/Window*.cpp`. `ModuleEditor` creates the windows. |
| A component | `Source/Component*.cpp` |
| Loading and saving scenes | `SceneFormat`, `ModuleScene` |
| Drawing | `ModuleRenderer3D`, `Graphics`, `Presentation`. See [Rendering](Vulkan.md). |
| Cameras, skyboxes, camera feeds | `Camera*.cpp`, `ComponentCamera` |
| The steps of one drawn view | `ForwardPass` |
| Pipeline selection and shared work | [RenderPipeline](../Source/RenderPipeline.h), [ForwardPass](../Source/ForwardPass.cpp), [shared 3D settings and post processing](../Source/Pipelines/Shared) |
| Rasterized | [RasterizedPipeline](../Source/Pipelines/Rasterized) |
| Ray-tracing | [RayTracingPipeline, ray lighting, queries and shaders](../Source/Pipelines/RayTracing) |
| Polyx | [PolyxPipeline, grid, snapping and texel splatting](../Source/Pipelines/Polyx) |
| Game UI | `ModuleUI`, `UIRenderer`, `UIStyle`, `UIEditor`, `ComponentUI`, `Managed/Lightsteam/UI.cs` |
| Shaders and materials | `Shader*.cpp`, `Material.cpp`, `BaseShaders.h` |
| The C# API | `Managed/Lightsteam`, `ScriptRuntime.cpp` |
| Export | `GameBuilder.cpp`. See [Game export](BuildingGames.md). |
| Ember | `Source/Ember*.cpp`, `ModuleAI.cpp`, `ModuleEvolveEmber.cpp`, `WindowEvolveEmber.cpp` |

[Building](Building.md) · [Testing](Testing.md) · [Contributing](../CONTRIBUTING.md)
