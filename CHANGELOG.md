# Changelog

The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/). Entries before this file was created come from the earlier README and the commit history.

## [Unreleased]

Work since December 2026. The engine reports version 0.4.1.

### Added

- Models, meshes, prefabs, animations and skeletons show their picture in the Library, like in Vault. Hover over a tile to play its animation. List rows and **All Assets** show small pictures, also for materials.
- Drag from an empty area in Vault to select assets with a box, like in the Library.
- An open model in the Library lists its animation clips after its meshes. Unnamed meshes read **Mesh 1**, **Mesh 2** and so on instead of an ID.
- Game UI: canvases for the screen and the 3D world, text, buttons and other controls, layouts, stylesheets, animations and a Canvas editor. Scripts use the `Lightsteam.UI` namespace.
- Cameras can be orthographic, share the screen, draw selected layers and keep a fixed aspect ratio.
- Skyboxes, and Render Textures for camera feeds.
- Animation curves, bounds, planes, integer vectors and more functions in the C# math library.
- The Project Manager sorts projects by name, version or date.
- Ember can filter the Hierarchy by name, folder and component and read large results in pages. Scene procedures warn about siblings placed at the same position.
- The Inspector has a searchable property grid for objects and Library assets. During Play, select **Keep on Stop** on a node or component to retain its final values in the scene.
- Evolve Ember can practise, suggest changes and score results with ChatGPT and Claude Code profiles. It checks sign-in before practice and shows which requests use API billing.
- Ember supports your Claude plan through the installed Claude Code client. Anthropic API keys remain available.
- Ember can use your ChatGPT plan for eligible OpenAI requests. You can still use an API key.
- Vulkan 1.3 renderer in place of OpenGL, with HLSL shaders and offline validation.
- Shader and material properties, blend and depth states for each material, and directional, point and spot lights with linear lighting.
- C# gameplay with its own API, script compiler and private .NET runtime.
- Dockable Code Editor for C#, shaders and documents.
- Jolt physics: rigid bodies, colliders, joints, character controllers, contacts and queries.
- Project Manager, Project Settings and game export.
- Prefabs, project history and restoring deleted assets.
- Scene grid, snapping, draw modes and gizmo settings, and gizmos drawn by scripts.
- Hold the right mouse button and scroll to adjust the Scene camera's fly speed. The editor remembers it for each project.
- Ember, the AI assistant, with approvals, window permissions, skills, background gameplay checks and usage tracking.
- Evolve Ember window, where Ember practises to get better results from a model, as an editor module with its own `Evolve Ember` Library root.
- Module-owned Library roots and per-folder access flags for the user and AI.
- Built-in manual with search and F1 help.

### Changed

- Ember Chat slides in from the right like the Library and no longer docks or floats. The Scene, Game and Library make room for it. Drag its left edge to resize it and press **Escape** to step back and close it.
- Ember and its workers show their activity at the right end of the Scene toolbar and over the running Game.
- **Escape** closes the Library or Ember Chat, whichever has the focus. From the Scene, it closes the one you used last.
- **Ctrl+Space** hides or restores the editor tools, instead of **Shift+Space**. The Library no longer has its own shortcut.
- Moved Scene Tools into the Scene viewport. View controls use icons on the left and transform and snapping controls sit on the right. Narrow windows tuck extra controls into **More Scene tools**.
- The Scene navigation cube stays visible when you move the pointer away.
- Removed **Nodes** and **Ember** from the top menu bar. Open Ember tools from **View** and add the Ember character from **Hierarchy > New > Ember**.
- Moved the Inspector lock next to the window options menu. It stays visible but disabled when there is nothing to inspect.
- Scripts have two clocks. `GameTime` counts real session time and `WorldTime` the simulation, which can slow down or pause. `WorldUpdate` and `WorldLateUpdate` follow world time.
- The engine is 64-bit only and uses current versions of all libraries. See [dependencies](Source/External/X64-DEPENDENCIES.md).
- New theme, icons and logo.
- New Library, Console, Configuration and Scene windows.
- Evolve Ember practice results moved from `Assets/Ember Practice` to the `Evolve Ember` Library root. The root is visible to you and hidden from AI. Existing files are not moved.
- The documentation was rewritten.

### Fixed

- **Move to Recycle Bin** in Vault removes every selected asset instead of only one.
- **Escape** no longer closes the Library together with its open menu.
- Imported models are no longer mirrored. Existing imports stay mirrored until you import them again.
- The Ember character plays the matching animation when turning left or right.
- The Scene grid no longer flickers on surfaces that share its plane. **Draw on top of meshes** is off by default.
- Ember keeps track of work skipped after an error and returns to the checklist after answering a status question.
- Conditional assignments in Ember procedures now carry through to later steps in the same iteration. Use `set` to update an existing variable.
- Shader errors for `Blend Alpha` now suggest the correct blend factors and leave the next directive out of the error.
- Ember Chat respects your choice of panel if you switch away after quoting documentation.
- The Project Manager sorts engine versions numerically, uses the same comparison for version warnings and ignores generated `Project` files when checking modification times.
- External edits under `Evolve Ember` refresh the Library without switching you back to `Assets`.
- Local Ollama connections work without an API key.
- Ember checks access to linked Library attachments again before sending them.
- An older background compilation can no longer replace diagnostics for a newer script revision.

## [0.3] - 2023-01-15

### Added

- Material and shader assets that can be created and edited in the engine.
- Shader text editor.
- Play, Pause and Tick.

### Fixed

- Material import and export, the game camera and memory use.

## [0.2] - 2022-12-04

### Added

- Saving and loading of scenes, and serialization of all resources to custom files.
- Dragging meshes and textures onto the Inspector.
- Frustum culling and selection with the mouse.
- Game camera beside the editor camera, and a choice of the active camera.
- List of active resources.
- Transform gizmos.

## [0.1] - 2022-11-01

### Added

- Import of FBX models and textures by drag and drop.
- Shader with a simple light.
- Move, rotate and scale.
- Free camera.
- Transform, Mesh Renderer and Texture components that can be turned off.

[Unreleased]: https://github.com/MrIllas/Lightsteam-Engine/compare/v0.3...HEAD
[0.3]: https://github.com/MrIllas/Lightsteam-Engine/compare/v0.2...v0.3
[0.2]: https://github.com/MrIllas/Lightsteam-Engine/compare/v0.1...v0.2
[0.1]: https://github.com/MrIllas/Lightsteam-Engine/releases/tag/v0.1
