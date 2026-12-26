# Game

**View > Scene & Game > Game** shows the scene through the main camera, as the player sees it. **No Main Camera set!** means that the scene has no active main camera. Choose one under **Configuration > Diagnostics > Game**.

## Playback controls

| Control | Effect |
| --- | --- |
| **Play** | Checks the scripts and runs a copy of the scene |
| **Pause**, **Resume** | Freezes and continues the game |
| **Tick** | Advances one step of 1/60 second while paused |
| **Stop** | Restores the original scene and applies any checked Inspector values |

To pause only the simulation, set **World speed** to zero in [Project Settings > Time](Project-Settings.md#time). Input, menus and camera scripts can keep running. Editor **Pause** freezes both clocks. **Tick** advances both clocks and physics once, even at zero world speed.

Click inside Game to give it the keyboard and mouse. Keys pressed in another panel do not reach the game. Press **Escape** to release a [locked cursor](../API/Cursor.md). Pause and switching to another window also release it.

**Shift+Space** maximizes panels in the editor, so test that combination in an exported game.

## Changes during Play

By default, Stop discards changes to the running scene. Use [Keep on Stop](Inspector.md#keep-on-stop) on a node or component to carry its final values into the editable scene. These choices reset after each run. Files that your scripts write to disk stay.

You can edit and compile scripts while the game runs. The new code applies on the next Play.

## Differences from an exported game

- [Application.Quit](../API/Application.md#quit) presses Stop in the editor.
- [Screen](../API/Screen.md) reports the size of the game image. Changes to resolution and fullscreen only apply in an exported game.
- `Input.MousePosition` starts at the top left of the game image.

Scripts can draw on the game image with [game gizmos](../Scripting/Gizmos.md#game-gizmos).

[Camera](../API/Camera.md) · [WorldTime](../API/WorldTime.md) · [C# behaviours](../Scripting/Behaviours.md)
