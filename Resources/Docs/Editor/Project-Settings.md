# Project Settings

**View > Settings > Project Settings** holds the settings of your game. They save by themselves to `BuildSettings.json` when you finish editing a field. The settings of the editor are in [Configuration](Configuration.md).

## Player and display

**Player** sets the product name, company, version and an optional `.ico` icon. **Display** sets the resolution, window mode and VSync of the exported game. A new project starts at 1280 × 720 in a window with VSync on. See [Build options](../Building/Export.md#build-options).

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
