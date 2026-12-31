# Lightsteam Engine documentation

Lightsteam is a 3D game engine for Windows. You build scenes in the editor, write gameplay in C# and export a game that runs on its own.

- **New here?** Follow [Your first project](Getting-started/First-Project.md). It takes you from an empty scene to a game you can share.
- **Looking for a C# member?** Type it in **Search docs**, for example `Input.GetKeyDown`.
- **Stuck on an error?** Start with [Troubleshooting](Troubleshooting/Diagnostics.md).

Press **F1** in any window to open its page. In the Code Editor, F1 looks up the C# name under the cursor. See [Docs](Editor/Docs.md) for more ways to use this manual.

## Find an editor command

Press **F3** or choose **View > Command Palette**. Type `compile`, `snap` or `audio mixer`.
Each result shows its location and any shortcut. Unavailable commands explain what you need
to do first. Click a result or use **Up** and **Down** followed by **Enter**. Press **Escape**
to close the palette without running anything.

Choosing a setting opens its page. Choosing a toggle changes it immediately. New nodes go
under the selected object, or at the scene root when nothing is selected. While a running
Game has focus, F3 goes to the game.

## Common tasks

| I want to | Read |
| --- | --- |
| Place Ember or animate a rig | [Animation](Editor/Animation.md), [Animator](Editor/Animator.md) and [Timeline](Editor/Timeline.md) |
| Bring in models and textures | [Importing assets](Assets/Import.md) |
| Place, move and snap objects | [Scene](Editor/Scene.md#transform-tools) |
| Change a color or make glass | [Materials](Assets/Materials.md) |
| Play a sound or crossfade music | [Audio Mixer](Editor/Audio-Mixer.md) and [Audio from C#](API/Audio.md) |
| Make a menu or a HUD | [Build a game interface](Editor/Game-UI.md) |
| Set up split screen or a camera feed | [Game](Editor/Game.md#cameras) and [Camera](API/Camera.md) |
| Add bloom, outlines or my own screen effect | [Post-Processing](Editor/Post-Processing.md) |
| Add a light | [Hierarchy](Editor/Hierarchy.md#nodes-and-primitives) |
| Move a player with the keyboard | [Input and player movement](Scripting/Behaviours.md#input-and-player-movement) |
| Shape a movement with a curve | [Curves](Editor/Inspector.md#curves) |
| Add gravity and collisions | [Physics in the Inspector](Editor/Inspector.md#physics) |
| Reuse an object many times | [Prefabs](Editor/Prefabs.md) |
| Switch to another scene | [Scene.Load](API/Scene.md#load) |
| Undo a change or restore a file | [History](Editor/History.md) |
| Learn the keyboard shortcuts | [Scene](Editor/Scene.md#camera-shortcuts), [Hierarchy](Editor/Hierarchy.md#keyboard-shortcuts), [Code Editor](Editor/Code-Editor.md#keyboard-shortcuts) |
| Share my game | [Building a Windows game](Building/Export.md) |
| Set up the AI assistant | [Ember](Editor/Ember.md#quick-start) |

If you know another engine, see [Coming from another engine](Scripting/Behaviours.md#coming-from-another-engine).

## Browse by topic

- **Getting started**: [Your first project](Getting-started/First-Project.md) · [Projects and scenes](Getting-started/Overview.md)
- **Editor**: [Scene](Editor/Scene.md) · [Game](Editor/Game.md) · [Hierarchy](Editor/Hierarchy.md) · [Inspector](Editor/Inspector.md) · [Prefabs](Editor/Prefabs.md) · [Library](Editor/Library.md) · [Vault](Editor/Vault.md) · [Code Editor](Editor/Code-Editor.md) · [Console](Editor/Console.md) · [History](Editor/History.md) · [Project Settings](Editor/Project-Settings.md) · [Configuration](Editor/Configuration.md) · [Docs](Editor/Docs.md) · [About](Editor/About.md)
- **Assets**: [Importing](Assets/Import.md) · [Materials](Assets/Materials.md) · [Shaders](Assets/Shaders.md)
- **Game UI**: [Build a game interface](Editor/Game-UI.md) · [UI from C#](API/Interface.md)
- **C#**: [Behaviours](Scripting/Behaviours.md) · [Gizmos](Scripting/Gizmos.md) · [API overview](Scripting/API-Overview.md)
- **Ember**: [Overview](Editor/Ember.md) · [Chat](Editor/Ember-Chat.md) · [Tasks](Editor/Ember-Tasks.md) · [Providers and cost](Editor/Ember-Providers.md) · [Permissions and privacy](Editor/Ember-Permissions.md) · [Evolve Ember](Editor/Evolve-Ember.md)
- **Finishing**: [Building a Windows game](Building/Export.md) · [Troubleshooting](Troubleshooting/Diagnostics.md)
