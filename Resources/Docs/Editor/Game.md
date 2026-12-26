# Game

**View > Scene & Game > Game** shows the combined screen output. Select a camera and check **Main Camera** in its Inspector or use **Configuration > Diagnostics > Game**. A build scene requires one active main camera, unless it only shows an **Overlay** [Canvas](Game-UI.md#choose-a-canvas). Changing the main camera during Play lasts until Stop.

## Cameras

Select a camera to preview its view in the lower right of Scene, even when disabled. Drag its upper-left corner to resize it. The preview shows that camera alone. Expand **Statistics** in the Inspector to inspect visibility and draw counts.

For split screen, set **Viewport Rect** to (0, 0, 0.5, 1) on the main camera and (0.5, 0, 0.5, 1) on a second **Always** camera. For a minimap, use **Orthographic**, a higher **Depth**, and (0.75, 0, 0.25, 0.25). **Culling Mask** uses Project Settings layer names. Screen HUD drawing runs once over the composition.

## Skyboxes

Create a **Skybox** in the Library. Choose a 2:1 panorama or assign all six faces. At zero rotation, an unrotated camera looks at Front (−Z). Right is +X and Top is +Y. Adjust rotation in degrees, tint and exposure. Set the camera's **Clear Flags** to **Skybox** and assign the asset. The sky is a visual background. Lights and ambient color remain independent.

## Camera feeds

1. Create a **Render Texture** in the Library. Set the pixel dimensions, filtering, wrap mode and depth buffer. The default is 1024 by 1024 RGBA8.
2. On a second camera, select **Render Texture** as its render mode and assign the asset to **Target Texture**.
3. Assign the same asset to the Albedo slot of an Unlit material on a monitor mesh.
4. Choose **Every Frame**, **Every N Frames**, or **Manual**. With Manual, call [Camera.Render](../API/Camera.md#render) from a script.

The last image stays visible between updates and when the camera is disabled. A camera that sees its own feed uses the previous image, initially black. Cameras that depend on each other use the same rule. A feed contains no screen HUD.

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
