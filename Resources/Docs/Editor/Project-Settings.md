# Project Settings

**View > Settings > Project Settings** holds the settings of your game. They save by themselves to `BuildSettings.json` when you finish editing a field. The settings of the editor are in [Configuration](Configuration.md).

## Player and display

**Player** sets the product name, company, version and an optional `.ico` icon. **Display** sets the resolution, window mode and VSync of the exported game. A new project starts at 1280 × 720 in a window with VSync on. See [Build options](../Building/Export.md#build-options).

## Rendering

Choose **Rendering > Default profile**. New projects start in **Standard 3D**. A camera set to **Inherit** follows the project or its assigned profile asset.

| Profile | Camera behavior |
| --- | --- |
| Standard 3D | Uses the camera resolution and the shaders assigned to materials. Supports MSAA. |
| Polyx | Enables [texel splatting](../API/Camera.md#texelsplatting) by default in both projections. Orthographic cameras keep grid snapping and Smooth Pan. Each camera has its own toggle. |

Choose the [material shader](../Assets/Materials.md) for each surface. Either camera mode can show a PBR metal shield, a cel-shaded character and scenery with custom shading together. Switching to Polyx keeps their lighting. **Color Levels** and **Palette** are optional in both modes.

Older Realistic, Anime, Painted and Retro settings load as Standard 3D. Existing material assignments stay intact. For a look previously supplied by the preset, choose **Lightsteam/PBR**, **Lightsteam/Cel**, **Lightsteam/Flat** or **Lightsteam/VertexLit** on the material. Enable **Tone Map** on the camera if needed. Choose Polyx for a pixel grid. Replace references to retired C# enum members in game scripts.

To try the same assets under different styles, choose **Include editable rendering showcase** in the Project Manager when you create a project. Switch the [camera profile](../API/Camera.md) to compare the main view and the portrait. The sample assets belong to your new project.

### Standard 3D quality

Under **Rendering > Standard 3D quality**, start at render scale 1, leave shadow
limits per light and choose **Camera** to keep each camera’s anti-aliasing. Compare
FXAA and 2× or 4× MSAA at full resolution before lowering the scale. Set ambient
occlusion above zero for extra contact shading. Start with a radius of 0.4 m and
eight samples. Lower the radius for small props or if you see halos along edges.

For a Standard 3D game, try these optional controls one at a time.

- Set **Ambient occlusion** above zero and turn on **Ground-truth AO (GTAO)** to
  replace the spiral sampling pattern. **Sun contact shadows** uses the same depth
  pass to recover fine shadows near the caster.
- Increase **Soft shadows (PCSS)** for broader penumbrae on filtered lights.
  **Cache static shadows** skips unchanged tiles. A moving sun or moving geometry
  can force redraws.
- Raise **Screen reflections** on scenes with smooth materials. Place
  [reflection probes](Lighting.md#local-reflections) for scenery outside the frame.
- Set **Dynamic resolution** to adjust the scene resolution between **Minimum scale**
  and the selected render scale according to the **GPU budget**. **Temporal upscaling**
  works independently and replaces MSAA and FXAA where supported. At full resolution
  it provides temporal anti-aliasing. Screen UI keeps the output resolution.

Enable [Override Quality](../API/Camera.md#standard-3d-quality) for a specific
camera, such as a portrait. Check its rendered size, effective anti-aliasing and
occlusion state in the Inspector after it draws. Polyx keeps its own sampling grid.

### Share a look between cameras

1. In the Library, create a **Rendering Profile**. The resulting `.renderprofile` file holds a profile selection, grading, ink, color levels, an optional palette and an ordered list of full-screen materials.
2. Select it in **Project Settings > Rendering > Profile asset** for cameras set to **Inherit**, or assign it directly to **Profile Asset** on a camera. An explicit camera preset skips the project asset. With a directly assigned asset, that preset selects Standard 3D or Polyx while keeping the asset's effects.
3. Use **Add effect** for a material made from the [Full Screen shader template](../Assets/Shaders.md). Use **Up** to reorder the list. Each of the eight available slots reads the previous pass's linear color through `source` and the original camera depth through `sceneDepth` when available. The camera's own **Post Material** runs last, before grading and palette mapping.
4. To change one camera independently, enable **Override Post Effects**. This skips the shared materials and uses that camera's own grading, ink and palette. The camera controls exposure and pose rate. Standard 3D cameras can inherit render scale and anti-aliasing from the project.

In the showcase, open `Assets/Rendering/Studio.renderprofile` and inspect its `StudioGrade` material. Stop Play and change the tint or brightness. Try another camera with that asset and toggle **Override Post Effects** to compare the two looks.

Compare the polished and brushed copper spheres under the same panorama lighting. In `Assets/Rendering`, select `BrushedNormal.tga` to inspect [normal map filtering](../Assets/Import.md#textures). Open `Brushed copper.material` and reduce `normalScale` to 0 to see how the grooves change the highlights. The `StudioWave` [generated texture](../API/RenderTexture.md#generator) drives the band around the center platform.

To compare perspective modes, select **Polyx perspective** in the Hierarchy and enable **Main Camera** in the Inspector. Then do the same for **Polyx perspective low resolution**. The cameras share the same position, field of view and 270-row setting. The first uses texel splatting, the second uses a low-resolution perspective image.

To try the editable water shader, assign `Water.material` to a subdivided mesh lying in the XZ plane with +Y up. Adjust `waveHeight`, `wavelength` and `waveSpeed`. The sample leaves this material unassigned so you can choose where the water belongs.

## Layers

A layer is a number from 0 to 31 on every object. Use layers to decide which objects collide and which ones a raycast finds.

Name slots 3 and 6 to 31 with unique names. The others are reserved: 0 Default, 1 TransparentFX, 2 Ignore Raycast, 4 Water and 5 UI. Raycasts skip layer 2 unless you ask for it.

Choose the **Layer** of an object in the [Inspector](Inspector.md). Objects store the number, so renaming a slot does not affect them. Update scripts that use the name, such as [LayerMask.GetMask](../API/LayerMask.md#getmask), and restart Play.

## Time

Open **View > Settings > Project Settings > Time** during Play. Drag **World speed** or Ctrl-click to enter a multiplier from 0 to 10. Zero pauses the simulation. A positive value restarts it. Speed changes apply on the next frame and reset to 1 on Stop. The Time page shows live session data and saves nothing to disk.

- **Game time** shows unscaled elapsed seconds, frame duration, frame count and editor pause.
- **World time** shows simulation seconds, frame duration, advancing frames, world pause, effective speed, fixed steps this frame, total steps and discarded seconds.

Effective speed divides this frame's world delta by the game delta. At 30 FPS, a request for 10x can deliver at most 4x because physics can take eight steps per frame. See [WorldTime](../API/WorldTime.md) for the calculation.

## Physics

**Gravity** is in metres per second squared. The default is -9.81 on Y.

**Layer collisions** is a grid of the named layers. Clear a box to let the objects of two layers pass through each other. All layers collide at first.

Scripts can change both during Play with [Physics.Gravity](../API/Physics.md#gravity) and [Physics.IgnoreLayerCollision](../API/Physics.md#ignorelayercollision). Stop restores them.

## Game UI

These settings apply to every [Canvas](Game-UI.md) of the game.

| Setting | Effect |
| --- | --- |
| Rendering backend | **GPU** or **CPU** drawing for each Canvas with the backend **Project**. See [Choose a Canvas](Game-UI.md#choose-a-canvas). |
| Theme | A stylesheet for the whole game, made with **New > UI > Theme** in the [Library](Library.md#creating-assets). |
| UI scale | Makes every interface larger or smaller, from 0.5 to 3. |
| Reduced motion | Turns off UI animations and color transitions. |

## Build Settings

**Ctrl+Shift+B** opens this category.

- **Scenes in build** lists the scenes of the game. **Add Open Scene** adds the current one and **Add Scene...** another file. The first ticked scene starts the game.
- Scenes are numbered from 0 in this order. Unticked scenes get no number, so moving or disabling a row changes what `Scene.Load(1)` opens.
- **Additional resources** includes assets that only scripts find by ID or name.
- **Output folder** must be outside `Assets`, `Packages`, `Project` and Ember's Vault.

See [Building a Windows game](../Building/Export.md) for every option.

## Ember

**Ember > AGENTS.md** holds your instructions for [Ember](Ember.md) in this project, such as naming rules. Edit it in **Source**, **Split** or **Preview** and press **Ctrl+S**. Only saved instructions apply.

- Type **$** to mention a skill, for example “Use $grilling before designing a new level.” This works for Manual skills too.
- Keep the file under 64 KiB and leave out passwords and keys, because it is sent to your provider.
- When the file comes from outside or another program changed it, Ember asks you to review and trust it first. If you were editing, compare the two versions and keep one.

Duplicated projects include this file. Exported games do not.

[Building games](../Building/Export.md) · [Scene loading](../API/Scene.md)
