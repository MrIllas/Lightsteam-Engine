# Post-Processing

Post-processing effects change the finished picture of a scene, such as a glow around lamps
or darker corners. Open **Panels > Post-Processing** to choose them.

The effects belong to the scene and live in a `.renderprofile` asset, so several scenes can
share one look. Every camera draws them unless you turn off its **Post-Processing** checkbox.

## Add an effect

1. Open a scene and choose **Panels > Post-Processing**.
2. Click **New** for an empty asset, or **Duplicate** to start from the current one. Save the
   scene to keep the link.
3. Click **Add effect** and choose one. It starts with a value you can see.
4. Change its settings. Use the checkbox beside its name to compare. Turning an effect off
   keeps its values. **Remove** deletes it from the asset.

A new Standard 3D project starts with a default asset that contains only **Tone Mapping**. Scenes
without their own asset show it as **Project default**, and changing it affects all of them.
Choose another one in
**Default post-processing** under [Project Settings > Graphics](Project-Settings.md#share-a-look-between-scenes).
A Polyx project starts without one.

The window is read-only during Play. Use [PostProcessing](../API/PostProcessing.md) to change
effects from a script.

## Built-in effects

The engine draws these in a fixed order. In Polyx, **Add effect** hides the ones it cannot draw, and an
asset that already has them shows them as unused.

| Group | All pipelines | Not in Polyx |
| --- | --- | --- |
| Light | **Exposure** (manual or automatic), **Tone Mapping**, **Bloom** | |
| Color | **White Balance**, **Color Adjustments** | **Lift Gamma Gain**, **Color Lookup** |
| Lens | **Vignette** | **Depth of Field**, **Motion Blur**, **Lens Distortion**, **Chromatic Aberration**, **Film Grain** |
| Style | **Outline**, **Color Reduction** (levels or a palette, with dithering) | |

To outline only certain objects, open **Outline > Layer Mask**, choose **Nothing**, then select
one or more layers. **Everything** restores the default. The mask uses each object's **Layer**.
Other objects stay visible and can block lines behind them. **Ink > Off** on a mesh still wins.

Fog is part of [Lighting](Lighting.md). Anti-aliasing, ambient occlusion and screen reflections are
quality settings in [Project Settings](Project-Settings.md#standard-3d-quality). Aperture, shutter
and ISO stay on the camera.

## Your own effects

Create a [full-screen shader](../Assets/Shaders.md#fullscreen-post-effects) and a material that
uses it. The material then appears in **Add effect** under **Your effects**. An asset holds up to
eight of them.

- **Runs** decides when the effect draws. **Before grading** works on the bright, unprocessed
  picture, which suits fog or light effects. **After grading** works on the finished picture, after
  the built-in effects and anti-aliasing, which suits a CRT screen or a color filter.
- **Up** and **Down** change the order. Effects that run after grading always come after the others.
- The settings belong to the material, so every asset that uses the material shares them. Click
  **Duplicate** beside the effect to give this asset an independent copy.

The game UI is drawn on top of every effect.

## Choose what the Scene view shows

Click the sparkles button beside **Draw mode** in the Scene toolbar to turn all effects on or off in
the Scene view. Open its arrow menu to turn a single effect on or off. This changes only your Scene
view. The asset and the game stay as they are, and the editor remembers your choice.

## Cameras

Each camera has a **Post-Processing** checkbox, which starts on. While it is off, the camera skips
the whole asset, including exposure and tone mapping. Lighting, fog and the
[physical exposure](../API/Camera.md#physical-exposure) of the camera still apply. The checkbox
turns off when you switch a camera to **Render Texture**. Turn it on again if the texture needs
the effects.

Cameras that draw over each other with **Don't Clear** share one picture. The effects run once, right
after the last camera with the checkbox on. For example, with effects on the world camera and not on a
weapon camera above it, the world gets the effects and the weapon stays clean. **Depth Only**
cameras each process their own picture.

FXAA runs once on the shared picture. When a material runs **After grading**, FXAA runs before
that material. Any cameras that draw on top with **Post-Processing** off then stay unfiltered.
Otherwise FXAA includes those cameras too.
