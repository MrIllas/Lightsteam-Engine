# Game

**Game** shows the combined screen output while you play. Select a camera and check **Main Camera** in its Inspector or use **Configuration > Diagnostics > Game**. A build scene requires one active main camera, unless it only shows an **Overlay** [Canvas](Game-UI.md#choose-a-canvas). Changing the main camera during Play lasts until Stop.

## Cameras

Cameras look along local +Z. Positive X rotation tilts the camera down and positive Y turns it right. A camera at (0, 5, −5) with rotation (45, 0, 0) looks at the origin. See [Camera.Forward](../API/Camera.md#forward).

If no camera or overlay is rendering, you can fix the view directly in **Game** while
editing the scene.

- Choose **Make Main** beside an active screen camera.
- Choose **Show in Hierarchy** to locate a disabled camera, an inactive parent or a
  camera that renders to a texture. Check the object and camera settings in Inspector.
- Choose **Create Main Camera** to add a camera with an Audio Listener and select it.

Stop Play and return from prefab editing to use these controls. A working overlay-only
menu or an **Always** camera keeps rendering normally.

Select a camera to preview its view in the lower right of Scene, even when disabled. Click
**Pin** to keep that camera in view while you select and move a light or prop. Click **Unpin**
to follow the selection again. Drag the upper-left corner to resize the preview. It shows
that camera alone. Expand **Statistics** in the Inspector to inspect visibility and draw counts.

For split screen, set **Viewport Rect** to (0, 0, 0.5, 1) on the main camera and (0.5, 0, 0.5, 1) on a second **Always** camera. For a minimap, use **Orthographic**, a higher **Depth**, and (0.75, 0, 0.25, 0.25). **Culling Mask** uses Project Settings layer names. Screen HUD drawing runs once over the composition.

## Aspect ratio

Press **F3** and choose **Game Aspect Ratio** to try the game at another aspect ratio or at a fixed resolution. **Free Aspect** fills the available space. The same popup shows the UI draw counts and, while you edit the scene, its cameras.

## Polyx

When you create a Polyx project, the Main Camera starts in **Orthographic** with
**Pixel Snapping** and **Smooth Pan** on, **Pixel Rows** at 180 and **Orthographic
Size** at 2.5. Set the grid and probe quality in [Project Settings > Graphics](Project-Settings.md#graphics).
The camera controls zoom, snapping, smoothing and splatting. The Scene view stays full resolution.

Turn off **Pixel Snapping** on a Polyx camera to stop rounding movement for that view.
This affects objects in both projections and the lens in orthographic views. It keeps
**Texel Splatting** and grid resolution independent. Turn snapping back on to restore
the camera's **Smooth Pan** and **Snap During Turns** preferences.

To check panning in Play, move the camera sideways without rotating it. The scene
stays aligned to the grid while the image moves in display pixels. At 2x, turning
off **Smooth Pan** makes the image advance two display pixels at a time. At 1x the
two settings look identical. Check the scale in the camera Inspector and enlarge
Game or lower **Pixel Rows** to reach 2x. At 1x zoom with **Adaptive columns**,
180 rows need at least 360 pixels of output height for 2x.

For an isometric game, select a camera and click **Apply isometric Polyx preset**.
This sets orthographic projection, a 45-degree yaw, a downward tilt of about 35 degrees and
a smooth 270-row grid. It keeps the camera's position. Reframe the view with the Transform
and **Orthographic Size**. For a front-facing view, choose **Polyx** and **Orthographic**
manually so the camera keeps its rotation.

1. Choose **Adaptive columns** for integer scaling at the current aspect. Use **Locked
   framing** to hold a fixed grid across displays or **Fill** to cover the screen. Check
   the actual grid, raster and scale in the camera Inspector.
2. Leave **Polyx Snap** on **Automatic**. Movement from scripts, physics and animation
   snaps for this camera. A rig keeps its attachments and joint offsets. Use **Parent group**
   for props that need a shared pivot. **Polyx Yaw** steps the heading in degrees. Leave it
   at zero for free rotation. To hold animation on this camera, try **Polyx Pose Rate** at 12.
3. For a clear view through obstacles, give the actor the **Target** reveal role and
   each wall the **Blocker** role. Set **Wall Fade** to 0.5 on this camera. A rear wall
   remains solid.
4. Add **Outline** in [Post-Processing](Post-Processing.md) and set **Crease** to 45 degrees for sharp corners. Choose
   **White** ink for a character against a dark wall, or **Off** to omit a mesh. Use an
   [independent camera layer](../API/PostProcessing.md#outline) for ink on fading walls.
5. Keep a second camera on **Standard** for a smooth portrait. Send it to a
   [camera feed](#camera-feeds) and display it in a screen HUD. The cameras share the scene
   and the simulation.

For click selection through a wall cutout, request a
[visual pick](../API/Camera.md#requestvisualpick) on the camera that draws the actor.
Use a physics raycast when you need to test the wall's collider.

**Texel Splatting (Experimental)** is on by default for both Polyx projections. In an
older scene, check the saved toggle on the camera. Orthographic cameras keep the pixel
grid, snapping and Smooth Pan with splatting on or off. Perspective cameras use each pivot's depth
for snapping and use full resolution with splatting on. Turn it off to use a
low-resolution perspective grid.

Look for **Probe captured** or **Probe reused** in the Inspector. Each patch samples the
material's shading in the camera view. Depth checks protect silhouettes and ordinary
geometry fills gaps. Check doorways and thin railings during a pan. See
[Camera](../API/Camera.md#texelsplatting) for limits and controls.

## Skyboxes

Open [Panels > Lighting](Lighting.md) to choose the scene sky. Create a **Skybox** in the Library to use a panorama or six faces. With zero rotation the front face points toward −Z, right toward +X and top toward +Y. Use **Clear Flags > Skybox** on cameras that should draw it. For independent skies on a portrait or camera feed, enable **Override Scene Lighting**.

## Camera feeds

1. Create a **Render Texture** in the Library. Set the pixel dimensions, filtering, wrap mode and depth buffer. The default is 1024 by 1024 RGBA8.
2. On a second camera, select **Render Texture** as its render mode and assign the asset to **Target Texture**.
3. Assign the same asset to the Albedo slot of an Unlit material on a monitor mesh.
4. Choose **Every Frame**, **Every N Frames**, or **Manual**. With Manual, call [Camera.Render](../API/Camera.md#render) from a script.

The last image stays visible between updates and when the camera is disabled. A camera that sees its own feed uses the previous image, initially black. Cameras that depend on each other use the same rule. A feed excludes the screen HUD.

For labels on a monitor, use a **Texture Canvas** with the same target and enable **Overlay
Camera**. It draws over the finished camera image at the texture's resolution on each refresh.
With no active camera writing the texture, use one Texture Canvas with **Overlay Camera** off.
A [texture generator](../API/RenderTexture.md#generator) takes exclusive ownership until you clear it.

## Playback controls

The controls are in the middle of the toolbar below the menu, and in the Command Palette (**F3**).

| Control | Key | Effect |
| --- | --- | --- |
| **Play** | F5 | Checks the scripts and runs a copy of the scene |
| **Pause**, **Resume** | F6 | Freezes and continues the game |
| **Step Frame** | F7 | Advances one step of 1/60 second while paused |
| **Stop** | F5 | Restores the original scene and applies any checked Inspector values |

To pause only the simulation, set **World speed** to zero in [Project Settings > Time](Project-Settings.md#time). Input, menus and camera scripts can keep running. Editor **Pause** freezes both clocks. **Step Frame** advances both clocks and physics once, even at zero world speed.

Click inside Game to give it the keyboard and mouse. Keys pressed in another panel do not reach the game. Press **Escape** to release a [locked cursor](../API/Cursor.md). Pause and switching to another window also release it.

**Ctrl+Space** hides or restores editor tools, including [Find](Scene.md#find-nodes) in the live Scene. Test that combination in an exported game.

## Changes during Play

By default, Stop discards changes to the running scene. Use [Keep on Stop](Inspector.md#keep-on-stop) on a node or component to carry its final values into the editable scene. These choices reset after each run. Files that your scripts write to disk stay.

You can edit and compile scripts while the game runs. The new code applies on the next Play.

## Differences from an exported game

- [Application.Quit](../API/Application.md#quit) presses Stop in the editor.
- [Screen](../API/Screen.md) reports the size of the game image. Changes to resolution and fullscreen only apply in an exported game.
- `Input.MousePosition` starts at the top left of the game image.

Scripts can draw on the game image with [game gizmos](../Scripting/Gizmos.md#game-gizmos).

[Camera](../API/Camera.md) · [WorldTime](../API/WorldTime.md) · [C# behaviours](../Scripting/Behaviours.md)
