# Changelog

The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/). Entries before this file was created come from the earlier README and the commit history.

## [Unreleased]

Work since December 2026. The engine reports version 0.4.1.

### Added

- A new **Animation** window with its own 3D view, timeline, curves and list of clips. Open it with a double-click on a clip in the Library or **Edit clip** on an Animator. It has its own **Save**, **Undo** and **Redo**.
- Select, move, copy, paste and delete several animation keys at once. Click bones in the 3D view and turn them with handles.
- A tab bar above the Scene that is always visible. Editors open beside the **Scene** tab. Drag a tab out to give the editor its own window.
- **Add clip** and **Expose bone** on the Animator component.
- Panels dock around the Scene. Drag a tab to an edge, and the Scene, the Game and the asset editors resize to the space that is left.
- A **+** on every tab bar adds a panel there from a searchable list. Asset editors list only their own panels, which can now be closed.
- The menu stays visible at the top of the editor. A toolbar below it has Play, Pause and Step Frame, and shows what Ember is doing. While you edit a prefab, it shows the controls of the prefab. **F1** opens the wheel with Find, Inspector, Ember and Library anywhere in the editor. Games can read it during Play.
- A thin bar along the bottom of the editor opens the Library and Console and shows background tasks, which were in the corner of the Scene.
- Hide the tab bar of a panel with **Hide** in its window menu. A small triangle stays in the corner. Double-click it to show the tab bar again, drag it to move the panel or right-click it for the window menu, which includes the Inspector lock.
- **Panels > Post-Processing** edits the effects of a scene. They live in an asset that several scenes can share. Add built-in effects or your own full-screen materials, and turn each one on or off.
- Your own effects can run after grading, on the finished picture, for example for a CRT screen.
- The sparkles button beside **Draw mode** in the Scene toolbar turns all effects on or off in the Scene view only, and its arrow menu turns single effects on or off.
- Scripts use `PostProcessing` to switch effects, change their values or replace the whole asset.
- Scripts in the Inspector show a number with their execution order on the node.
- Reference fields open a picker with a search, pictures of assets and the nodes of the scene. Choices apply while you browse, **Escape** restores the first value and the whole visit is one undo step. You can still drag assets and nodes onto the fields.
- Models, meshes, prefabs, animations and skeletons show their picture in the Library, like in Vault. Hover over a tile to play its animation. List rows and **All Assets** show small pictures, also for materials.
- Drag from an empty area in Vault to select assets with a box, like in the Library.
- Models update in the scene when their file changes or you import it again and choose **Replace**. They keep their IDs, edited materials, texture settings and clip edits.
- An open model in the Library lists its animation clips after its meshes. Unnamed meshes read **Mesh 1**, **Mesh 2** and so on instead of an ID.
- Game UI: canvases for the screen and the 3D world, text, buttons and other controls, layouts, stylesheets, animations and a Canvas editor. Scripts use the `Lightsteam.UI` namespace.
- Cameras can be orthographic, share the screen, draw selected layers and keep a fixed aspect ratio.
- Skyboxes, and Render Textures for camera feeds.
- Animation curves, bounds, planes, integer vectors and more functions in the C# math library.
- The Project Manager sorts projects by name, version or modified date.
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
- Built-in manual with search.

### Changed

- Changes to an animation clip are saved with the clip instead of the scene object, so every character that uses it gets them. Importing the clips again keeps them. Clip edits and copied clips that older scenes saved on an Animator are not used any more.
- Clip files are called `.lsanim` instead of `.animation`. Rename old files by hand. Characters link to the file instead of copying it.
- Post-processing belongs to the scene instead of each camera. Cameras keep one **Post-Processing** checkbox. Their own effects, **Override Post Effects**, **Post Material** and grading volumes are gone, together with `camera.Bloom` and the similar properties. A scene saved with the old camera settings does not open until you remove them from its `.sc` file.
- Fog comes only from the scene's Lighting asset. A camera with **Override Scene Lighting** has no fog.
- **New > UI** in the Hierarchy sorts its presets into Canvases, Containers, Controls, Graphics and Layout. **Canvas** and **UI Node** stay at the top.
- Double-click the name in a reference field to show the asset in the Library or frame the node in the Scene.
- Choosing a layer for an object with children asks whether to apply it to all children too.
- Closing the editor with unsaved changes shows one list of open scenes, prefabs, assets and code files. Check the items to save, then choose **Save**, **Don't Save** or **Cancel**.
- The Inspector lists scripts and built-in components together.
- In **Find**, one click selects a node and a double-click enters it.
- The Inspector has a single search field with the search icon inside it, instead of a separate **Find** button. **Ctrl+F** still jumps to it.
- Decimal fields show up to two decimals without extra zeros, or more for values below 0.01. They keep the full value and show it while you type.
- Ember Chat no longer shows your plan above the message box. **Manage usage** is in the Ember profile settings.
- Ember Chat slides in from the right like the Library and no longer docks or floats. The Scene, Game and Library make room for it. Drag its left edge to resize it and press **Escape** to step back and close it.
- Ember and its workers show their activity at the right end of the toolbar below the menu, also while you play.
- Ember's model requests no longer appear in Background Tasks. The toolbar and Ember Chat show their progress and errors.
- **Escape** closes the Library or Ember Chat, whichever has the focus. From the Scene, it closes the one you used last.
- **Ctrl+Space** hides or restores the editor tools, instead of **Shift+Space**. The Library no longer has its own shortcut.
- Moved Scene Tools into the Scene viewport. View controls use icons on the left and transform and snapping controls sit on the right. Narrow windows tuck extra controls into **More Scene tools**.
- The Scene always shows the view of every camera, not only the selected one. Gizmos set to **Always** are dimmer while their node is not selected. Projects with saved gizmo settings keep their own choice for cameras.
- **Fade Gizmos** looks at the size of a gizmo on screen, so large ones stay visible from far away.
- The Scene navigation cube stays visible when you move the pointer away.
- Removed **Nodes** and **Ember** from the top menu bar. Open Ember tools from **Panels** and add the Ember character from **Hierarchy > New > Ember**.
- Removed the **Scene** menu from the top menu bar. Focus the selection with **F** and switch fullscreen with **F11**, or find both in the Command Palette (**F3**).
- Removed the **Play** menu from the top menu bar. The toolbar and **F5** to **F8** control Play. **Game Aspect Ratio** in the Command Palette (**F3**) has the settings of the Game view.
- Moved the windows out of the **View** menu into two new menus, **Editors** and **Panels**.
- The default editor layout places the Inspector under the Hierarchy with its tab hidden.
- Moved the Inspector lock next to the window options menu. It stays visible but disabled when there is nothing to inspect.
- Scripts have two clocks. `GameTime` counts real session time and `WorldTime` the simulation, which can slow down or pause. `WorldUpdate` and `WorldLateUpdate` follow world time.
- In the Project Manager, the **Date** column is now **Modified** and shows the last time you edited or opened the project.
- The engine is 64-bit only and uses current versions of all libraries. See [dependencies](Source/External/X64-DEPENDENCIES.md).
- New theme, icons and logo.
- New Library, Console, Configuration and Scene windows.
- Evolve Ember practice results moved from `Assets/Ember Practice` to the `Evolve Ember` Library root. The root is visible to you and hidden from AI. Existing files are not moved.
- The documentation was rewritten.

### Fixed

- Clicking outside Ember Chat with the left or right mouse button leaves the message box, so the Scene camera keys no longer type into the chat.
- Hierarchy folder colors tint every row inside the folder and stay visible on hovered and selected rows.
- Hidden tab bars stay hidden between sessions, and showing one again with a double-click stays saved for later sessions.
- **Move to Recycle Bin** in Vault removes every selected asset instead of only one.
- **Escape** no longer closes the Library together with its open menu.
- Material previews show the front of the display model. Existing projects get the corrected model when you open them.
- New UI controls join the scene's Overlay or Camera Canvas instead of each adding another one.
- The glow of the built-in sky moves with the directional light, together with the light it adds to surfaces and reflections. Scenes without a Lighting asset follow the light too. Bake lighting again in scenes that use this sky.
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
