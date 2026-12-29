# Lightsteam Engine capability assessment and development plan

**25 December 2026 · Revision `c2b3ec0` · Windows x64 · Vulkan 1.3**

## What can a developer finish today?

Lightsteam has the building blocks for a small, single-player 3D game. A developer can assemble a level, move a character, simulate collisions, spawn prefab instances, drive game rules in C#, switch levels and export a Windows player. A first-person puzzle room with moving platforms, switches and a goal is a good fit.

**The biggest gap is finishing the player experience.** That same puzzle room needs audible feedback, readable menus, configurable controls and a way to resume after quitting. Today the developer would have to build much of that infrastructure in the game. A character-driven game also needs a way to play the animations already present in its source models.

I recommend making one small game playable from the title screen through a second level and a restart. Fix two consistency issues first, then deliver audio, input, UI and persistence against that game. Keep the existing scene graph, fixed-step physics and forward renderer. There is no performance evidence here to justify replacing them.

**Scope and evidence.** This is a source review of the clean checkout, including the native engine, managed API, editor, Ember, exporter, documentation and test code. I did not compile, launch, run tests or benchmark. “Available” means an implementation was found. “Missing” means I found no integrated engine workflow for the feature. C# or an external tool can sometimes fill that gap. The priorities assume a small offline Windows game. They change for other targets, as described below.

## Current capabilities and limits

| Area | Available in this revision | Practical limit |
| --- | --- | --- |
| Editor and projects | Project management, Hierarchy, Scene and Game views, Inspector, Library, code editing, Console, undo and redo. Play constructs a separate scene and Stop restores the authored one. | An edit must survive serialization to reach Play or a build. Camera settings show a concrete gap below. |
| Nodes and prefabs | Empty and spatial nodes, parented transforms, six primitives, nested prefabs, instance overrides, runtime cloning, component addition and delayed destruction. | External scene references must be assigned on instances. A reusable prefab cannot depend directly on a particular scene object. |
| C# gameplay | Roslyn compilation, Inspector fields, reload support, lifecycle and collision callbacks, math, curves, object queries and direct native calls for frequent operations. | No built-in coroutine scheduler or general project package workflow for NuGet. Timed sequences currently need script state or timers written by the game. |
| Physics | Jolt at 60 Hz with interpolation, rigid bodies, box, sphere, capsule and mesh colliders, triggers, layers, five joint types, character motion, casts and overlaps. | No dedicated 2D simulation. A fixed step alone does not establish multiplayer determinism. Fast-forward can exceed the physics budget. |
| Rendering | Vulkan forward rendering, frustum culling, sorted transparency, lit and unlit materials, custom HLSL shaders, ambient, directional, point and spot lights. | Up to 32 lights per view, with directional lights first, then nearest local lights. No built-in shadows or skybox. The standard lit shader uses albedo, specular and smoothness. |
| Models and animation | FBX and DAE model import, PNG, DDS and TGA textures, mesh hierarchies, editable animation curves and scripted transforms. | No glTF/GLB import path, imported skeleton and clip playback, skinned mesh renderer or animation blending. A curve can drive a door but cannot play a rigged walk cycle. |
| Input and UI | Keyboard, mouse, wheel, cursor control, resolution and fullscreen APIs. Game gizmos can draw text, icons, simple buttons and handles in the player. | No integrated gamepad or rebinding system. No authored screen layouts, focus navigation, font assets or reusable menu widgets. Editor ImGui panels do not provide a game UI workflow. |
| Audio | A script can decide when a sound should play, for example on a collision. | The asset registry, components, C# API and exporter lack a sound playback path. There is no built-in way to connect that collision to a sound. |
| Scenes and data | Build list, load by index or name, reload, serialized script fields, UUID-based asset references and editor support for JSON, Markdown and text. | Loading replaces the active root synchronously. No additive or streamed scene API found. Editor documents are skipped by the builder. Save slots, preferences and migration are left to game code. |
| Ember | Commands for scene changes, physics, materials, script editing, compilation, isolated Play checks and builds, with approvals. | Ember is an editor assistant. Enemy navigation still needs a runtime system or game scripts. Its command list also lacks dedicated prefab creation and override operations available in the editor. |
| Delivery and diagnostics | Shared core, separate player, dependency collection, loose or packed data, bundled managed runtime for scripted games, frame charts, render traces, GPU timestamps and smoke checks. | Windows x64 is the supported target. The packed archive is limited to under 4 GiB. No unified script, physics, memory and rendering profiler was found. Clean-machine operation remains unverified here. |

## Three findings to address first

### 1. Authored camera settings can disappear

[Ember's camera command](../Source/EmberEditor.cpp#L505) can change vertical field of view and near and far clipping distances. [ComponentCamera](../Source/ComponentCamera.cpp#L103) saves only the main-camera flag beyond the common component fields. Both [scene saving](../Source/ModuleScene.cpp#L290) and [Play](../Source/ModuleScene.cpp#L400) use serialized objects. A reconstructed camera can therefore return to the [defaults](../Source/Camera.cpp#L19) of 60 degrees, 0.1 and 500. A script that sets the lens at startup can mask this.

**Plan.** Persist and validate all three values, expose them in the Inspector, include them in history and prefab overrides, and retain defaults for older scenes. Set a camera to 75 degrees, 0.25 and 250 without a startup script. Confirm the values after undo and redo, reopening, entering Play, instantiating a prefab and exporting. Also open a legacy scene.

### 2. Fast-forward can separate game time from physics

[GameTime](../Source/GameTime.cpp) caps the frame interval at 0.1 seconds before multiplying by the time scale. [Physics::BeginFrame](../Source/Physics.cpp#L137) limits accumulated work to eight steps of 1/60 second. [The managed frame loop](../Managed/Lightsteam/Runtime.cs#L566) uses the frame delta for ordinary updates and a fixed delta for each physics step.

At 30 rendered frames per second and a scale of 10, a frame advances game time by about **333 ms**. Physics can advance only **133 ms**. A timed door can close before a physics-driven object reaches it. This is a calculation from the code. Actual behavior still needs a runtime check.

**Plan.** Keep the catch-up limit. Give gameplay timers and physics a shared simulation budget, expose unscaled time for menus and record discarded time. Specify how manual Tick, editor Pause and zero time scale differ. Compare elapsed time, fixed-step count and body travel at 30, 60 and 144 rendered frames per second, including a stall and fast-forward. Any difference beyond the remaining fractional step should have an explicit explanation.

### 3. A fresh clone lacks part of the validation suite

[Main.cpp](../Source/Main.cpp#L60) exposes native tests, and [PlayerMain.cpp](../Source/PlayerMain.cpp#L23) supports scene smoke checks. The local `Tests/Rendering.py` and `Tests/EmberTests.vcxproj` exist, but [the root Tests directory is ignored](../.gitignore) and Git lists no tracked files there. The [testing guide](Testing.md) acknowledges this. A contributor can run individual checks but cannot reproduce the full documented workflow from a clone.

**Plan.** Track reviewed test sources, small redistributable fixtures and the runner. Keep generated binaries, private projects and results excluded. Verify a fresh checkout can create a disposable project, run core tests, export both package modes and report a failing assertion with the scene and logs. A rendered image alone cannot confirm that a switch opens a door.

## Development sequence

Each milestone ends with an observable result in a game. The completion checks below are proposed work.

### Milestone 0 — Establish a reliable baseline

Resolve the three findings above. Build a two-room sample from primitives with a character controller, a pressure plate, a moving door, a collectible prefab and a level transition. Record expected positions, trigger events, pickup count and camera settings. Exercise the same rules in editor Play and the standalone player.

**Exit check.** A clean checkout can reproduce the sample. Stop restores the original scene. Both export modes reach room two, and deliberately breaking a trigger makes the check fail.

### Milestone 1 — Make the sample playable from a menu

| Order | Work | Completion check |
| --- | --- | --- |
| 1A. Input and timing | Extend the input module with named actions, keyboard, mouse and gamepad bindings, dead zones, rebinding and separate gameplay and menu contexts. Make unscaled time available to UI. | Unplug and reconnect a controller, change a binding and navigate Pause without moving the character or firing the action twice. |
| 1B. Audio | Add an application-owned audio module, clip resource, source and listener components, short effects, streaming music, volume groups and C# controls. Start with one supported import format for effects. | A pickup plays once, a moving source pans, music loops, muting works and repeated scene loads leave no orphaned voices. A missing device permits silent play. |
| 1C. Runtime UI | Use the input actions for focus and activation. Add screen-space layout, scaling, anchors, fonts, text, images, buttons, sliders and navigation. Keep the editor responsible for authoring and preview. | Start, pause, adjust volume, resume and restart using either keyboard or controller. Check two aspect ratios, long labels and UI scaling in the player. |
| 1D. Persistence | Provide a per-user, per-game writable location, separate settings and progress, versioned saves, safe replacement and backup recovery. Keep game-specific state in C#. | Quit in room two, relaunch from a read-only installation and recover the checkpoint, volume and controls. A damaged or older save must have a defined recovery path. |

Audio and persistence can start alongside input. UI depends on action routing. The first release candidate should complete this milestone on a Windows machine without the editor or development tools installed.

### Milestone 2 — Make authored content reusable

1. **Runtime data assets.** Add an explicit opt-in resource for structured gameplay data with validation, stable references, Inspector assignment and export. Keep ordinary editor documents excluded. Verify a balance table used only through a prefab loads in both package modes. A bad reference should identify the owning asset before export.
2. **Character animation.** Start with one rigged FBX fixture. Preserve skeleton hierarchy, bind poses, bone weights and clips, then add skinned rendering, playback, looping, cross-fades, events and preview. Reuse curves for scalar tracks. Verify idle-to-walk blending, independent prefab instances, correct bounds and matching poses after reimport and export. Add retargeting or root motion when the game needs them.
3. **Ember authoring coverage.** Expose prefab creation, placement, inspection, apply and revert through the same validated editor services. Extend discovery and Play assertions as each new feature lands. Verify Ember can create a pickup prefab, change its sound, undo the edit and confirm collection in Play without editing serialized scene data directly.

For a game built around animated characters, move the rigged import and playback proof into Milestone 0. A failed asset pipeline would change the feasibility of that game.

### Milestone 3 — Improve visual quality and measure scale

- **Rendering.** Start with one shadow-casting directional light, configurable bias and a fallback for materials without a shadow pass. Then add a sky environment, normal mapping and a small particle emitter for impacts and pickups. Compare reference images across camera movement, transparent surfaces and export. Check how a 33rd light affects the scene before expanding the light budget.
- **Profiling.** Combine existing render traces with script callback time, managed allocations and collections, physics steps, drops, asset loads and resident memory. Capture median and 95th-percentile frame times, peak memory and transition stalls on named target hardware. Set budgets from the intended game.
- **Loading and scale.** Measure a room change, repeated prefab spawning and a dense scene of repeated meshes. If loading dominates, separate background reads and decoding from engine-thread activation. If draw submission dominates, investigate instancing and level of detail. Confirm a measurable improvement with equivalent output and stable memory after repeated unloads.

## Work that depends on the game

| Target | First additional investment | What can be done today |
| --- | --- | --- |
| Enemies in navigable levels | Navigation mesh generation, path queries, obstacle handling and agent debugging | Script patrol points, line-of-sight queries and small state machines. |
| Dedicated 2D game | Authored orthographic game camera, sprites, atlases, sorting, tilemaps and optional 2D physics | Use textured quads and constrain 3D bodies to a plane. |
| Large worlds | Additive loading, persistent scene ownership, terrain tools, streaming and larger packages | Divide play into separate levels and use loose files when the archive limit matters. |
| Online multiplayer | Choose authority, tick ownership and state replication early. Prototype latency, loss and reconnection before designing networked gameplay. | Local simulation and fixed updates provide a starting point. No integrated multiplayer stack was found. |
| More platforms | Audit windowing, graphics requirements, managed runtime distribution, build tools and packaging per target | Treat Windows x64 with Vulkan 1.3 as the current delivery target. |

## How to decide a feature is complete

Follow one asset or component from creation through save, reload, prefab duplication, Play, Stop and export. Check the C# API, error reporting, dependency collection, cleanup and undo where applicable. Give Ember equivalent operations when it is expected to author the feature. Keep editor windows out of the player. Verify missing resources and older files as well as successful use.

For the first game, the deciding test is simple. A player on a clean machine can start a new game, change controls and volume, solve a room, quit, resume and finish without opening the editor.

## Source map

| Question | Implementation inspected |
| --- | --- |
| What does the player own? | [Application](../Source/Application.cpp), [scene lifecycle](../Source/ModuleScene.cpp), [component types](../Source/Component.h), [prefab merging](../Source/Prefabs.cpp) |
| What can scripts do? | [Gameplay](../Managed/Lightsteam/Gameplay.cs), [runtime objects](../Managed/Lightsteam/Objects.cs), [player controls](../Managed/Lightsteam/PlayerAPI.cs), [gizmos](../Managed/Lightsteam/Gizmos.cs), [compiler](../Managed/Tools/Compiler.cs) |
| What can be simulated? | [Physics world](../Source/PhysicsWorld.cpp), [queries](../Managed/Lightsteam/Physics.cs), [input](../Source/ModuleInput.cpp), physics test cases in `Source/PhysicsTest.cpp` at revision `c2b3ec0` |
| What reaches the screen? | [View and draw selection](../Source/Renderer.cpp#L121), [built-in shaders](../Source/BaseShaders.h), [Vulkan backend](../Source/Graphics.cpp), [render counters](../Source/RenderTrace.h) |
| What survives import and export? | [Resource types](../Source/Resource.h), [file recognition](../Source/ModuleResources.cpp#L348), [mesh import](../Source/MeshImporter.cpp#L308), [builder](../Source/GameBuilder.cpp#L94), [archive limits](../Source/GameArchive.cpp) |
| What can Ember author and verify? | [Commands](../Source/EmberActions.cpp), [API guidance](../Source/EmberGuidance.cpp), [Play checks](../Source/EmberPlayChecks.cpp) |
