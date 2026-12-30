# Camera

**Namespace**  `Lightsteam`
**Inherits**  [Component](Component.md)

A viewpoint attached to a scene object. The Game view combines active screen cameras. Projection methods use pixels measured from the top left of the entire screen or target texture. Once the engine binds a view for input, its projection stays fixed through the draw for that frame.

Settings can change during Play. A value outside its limits, and any change while you edit, throws `InvalidOperationException`.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
var camera = Camera.Main;
var mouse = Input.MousePosition;
if (camera != null && camera.ContainsScreenPoint(mouse) && Input.GetMouseButtonDown(MouseButton.Left))
{
    Ray ray = camera.ScreenPointToRay(mouse);
    Debug.DrawRay(ray.Origin, ray.Direction * 10, Color.Green, 1);
}
```

## Main

`static Camera Main { get; }`

Returns the main camera or null when none is available.

## Profile

All game cameras, including render textures and portraits, use the active
[graphics profile](Graphics.md#profileid). Change the profile during Play to
apply its quality settings across the game. Choose the [material shader](../Assets/Materials.md)
for each surface independently. The Scene view uses full-resolution rasterization
when the project uses Polyx.

`bool StandardStackFallback { get; }`

A `DontClear` overlay shares the base layer when the output rectangles and
sampling grids agree. Polyx also requires matching crops and display effects.
`StandardStackFallback` reports when incompatible depth sharing or a multiply
blend forces the stack to draw at native output resolution. The pipeline stays
active. Polyx retains motion snapping. Use `DepthOnly` when an overlay needs
only the earlier color.

An empty `DontClear` overlay with no post material or pending pick can be skipped.
It leaves the earlier cameras' sampling, exposure and depth intact.

## Standard 3D quality

Rasterized and Ray-tracing use the [active profile's quality settings](../Editor/Project-Settings.md#standard-3d-quality)
for render scale, anti-aliasing, shadows, occlusion, reflections and temporal reconstruction.
Read these diagnostics after rendering to see which effects the camera used.

| Read-only property | What it reports |
| --- | --- |
| `EffectiveSamples`, `EffectiveFxaa` | Actual samples per pixel and whether FXAA ran. Polyx uses one sample. |
| `OcclusionActive` | Whether the occlusion pass ran. |
| `DynamicActive`, `TemporalActive` | Dynamic resolution and temporal reconstruction. |
| `MotionActive`, `DepthOfFieldActive`, `LutActive` | Motion vectors, focus blur and color lookup. |

Call `ResetMotion()` after an abrupt cut. Changing graphics profiles resets
camera history automatically. Cameras sharing output depth can restrict
independent scaling and image effects.

New Rasterized and Ray-tracing scenes start with a sky, tone mapping and a
shadowed directional light. Set `Daylight` from 0 to 8 to use the built-in HDR
panorama when the camera supplies its own environment. Choose
`CameraClearFlags.Skybox` to see the sky. Assigning a [Skybox](Skybox.md)
takes precedence.

For a diagnostic view, set `DebugView` to a `CameraDebugView` value. Generated surface
shaders can show `Depth`, `Normals`, `LightClusters`, `ShadowTiles`, `Occlusion` or
`IndirectDiffuse`. Restore `Shaded` to see the material again. A custom fragment pass
controls its own output. Turn off grading for raw comparisons.

## Physical exposure

In Rasterized or Ray-tracing, enable `PhysicalCamera` and turn off auto exposure
for manual photographic control. `Aperture` is the f-number, `ShutterSeconds`
is the exposure time and `ISO` is the sensitivity. The read-only `EV100`
is log₂(aperture² × 100 / (shutter seconds × ISO)). Raising EV100 by one
halves the light recorded. `Exposure` remains a compensation in stops.

The renderer scales bright scene values before writing half-float targets.
Metering and temporal history account for that scale. Custom fragment programs
that write lit scene color should call [LS_EncodeRadiance](../Assets/Shaders.md#lighting-a-pixel).
Depth of field and motion blur have independent controls.

## Advanced grading and lenses

These controls apply in Rasterized and Ray-tracing. Set `OverridePost` to edit
the camera's local effects when a post-processing asset is assigned. Neutral values
for `Lift`, `Gamma` and `Gain` are black, white and white. For `GradingLut`, use a linear
RGB strip of width N² and height N, with N between 2 and 128. Red varies fastest and
blue selects the tile. Adjust `LutStrength` between 0 and 1.

`LocalExposure` balances extremes in the neighborhood of each pixel. Up to 64 spherical
`GradingVolumes` blend by camera position, weight and distance from the sphere. The blend
can change exposure, temperature, tint, saturation, contrast and local exposure.

Set `FocusDistance` in metres for focus blur. Strengths for
`DepthOfField`, `MotionBlur`, `Grain` and `ChromaticAberration` range from 0 to 1.
`LensDistortion` ranges from −1 to 1. All strengths start at zero.

## White balance and height fog

`Temperature` and `Tint` accept −1 to 1. Zero is neutral. Positive values shift
towards warm and magenta respectively. In Rasterized or Ray-tracing, set `FogDensity` from 0 to 2
at the world elevation `FogHeight` in metres. Density falls exponentially above that
height. Set `FogFalloff` to 0 for uniform fog or up to 10 for a shallow layer.
`FogColor` takes sRGB. Set `FogDensity` to 0 to turn fog off. A post-processing profile
supplies camera fog until you enable **Override Post Effects**. A linked scene supplies fog ahead of either setting unless **Override Scene Lighting** is enabled.

## PostProcessing

`PostProcessingProfile PostProcessing { get; set; }`

A `.renderprofile` asset shares grading, ink, a palette and up to eight full-screen
materials across cameras. Assign it under **Post-Processing Profile** in the
Inspector or set `camera.PostProcessing` during Play. This property returns
the local assignment. Set it to null to use the active graphics profile's
default asset. With neither asset assigned, the camera uses its local effects.

## OverridePost

`bool OverridePost { get; set; }`

Enable **Override Post Effects** to use the camera's local settings and skip the
shared asset's full-screen materials. The camera's [PostMaterial](#camera-effects)
always runs last in the material sequence, before grading. The override starts off.

Script properties such as `Outline` and `Palette` always read and write the
camera's local values. Enable the override to see those changes when a shared
asset supplies the current effects.

## EffectiveSamples

`int EffectiveSamples { get; }`

`bool EffectiveFxaa { get; }`

Choose anti-aliasing under [Project Settings → Graphics](../Editor/Project-Settings.md#graphics).
Check these properties after a draw or open **Statistics** on the camera to
see the result. Unsupported devices and incompatible depth-sharing stacks can
fall back to one sample.

## AutoExposure

`bool AutoExposure { get; set; }`

`float AdaptationRate { get; set; }`

`bool AutoExposureActive { get; }`

`void ResetExposure()`

Enable automatic exposure to adapt to changes in scene brightness. It starts off. The
`Exposure` setting adds compensation in stops to the automatic value. Set `AdaptationRate`
between 0.1 and 20 (default 3). Higher values respond faster.

Check `AutoExposureActive` after a draw. A device without the required high dynamic range
target or compute support uses manual exposure. Cameras sharing a depth layer also share
the final adjustment. Match their exposure settings and adaptation rates.

Automatic exposure holds its value while paused. A new main camera, a change in projection,
profile or resolution, switching between Play and edit mode, and large camera jumps restart
metering. Call `ResetExposure()` during Play for a deliberate cut within the same camera.
For a shared layer, call it on the base camera that owns the exposure meter.

## Camera effects

The camera applies effects before the screen HUD. Set `PostMaterial` to a full-screen
[material](Material.md) to process linear scene color before the grade. Set it to null to
remove the effect. All values below are writable during Play.

| Property | Default | Range and behavior |
| --- | --- | --- |
| `float Exposure` | 0 | -16 to 16 stops |
| `bool ToneMap` | false | Maps bright highlights into display range |
| `float Bloom` | 0 | 0 to 5 |
| `float BloomThreshold` | 1 | 0 to 100 |
| `float Saturation` and `float Contrast` | 1 | 0 to 2 |
| `float Vignette` | 0 | 0 to 1 |

## Outline

`float Outline { get; set; }`

Set the line strength from 0 (off, the default) to 1. Start with a depth outline at 0.8.
Override the line color or exclude a mesh with [MeshRenderer.Ink](MeshRenderer.md#ink).
A Polyx camera draws the lines on its pixel grid before enlargement.

## OutlineWidth

`int OutlineWidth { get; set; }`

Choose 1 to 4 pixels, with 1 as the default. Set [Outline](#outline) above zero to see
the lines. Width uses the camera grid. At 4x enlargement, a two-pixel line spans eight
output pixels. Perspective texel splatting draws outlines on its full-resolution output.

## InkColor

`Color InkColor { get; set; }`

Choose the sRGB line color for renderers using `InkMode.Camera`. The default is black.
`Outline` controls opacity. The camera ignores the color's alpha. A custom [Palette](#palette)
also applies to ink, so include the intended line color in your palette.

## Crease

`float Crease { get; set; }`

With [Outline](#outline) enabled, set a threshold from 1 to 180 degrees for lines where
surface normals change. Try 45 degrees for sharp corners. Lower angles pick out shallower
bends. Set 0 (the default) to skip the normal comparison. Boundaries between meshes can
still carry ink when the camera draws per-mesh lines or uses Polyx wall fade.

Per-mesh ink and crease lines require a camera layer with readable depth and high dynamic
range support. Cameras sharing a `DontClear` layer use a depth outline. The depth-only
fallback skips outlines when Polyx wall fade is active to avoid tracing the cutouts.

## ColorLevels

`int ColorLevels { get; set; }`

All three pipelines keep full color at 0, the default. Choose 2 through 256 levels per
channel to reduce colors after grading. For 16 levels per channel, set
`camera.ColorLevels = 16`. To add bands to lighting, choose a [Cel material](../Assets/Shaders.md).
A nonempty palette takes precedence over Color Levels.

## Palette

`Color[] Palette { get; set; }`

Choose up to 16 sRGB colors for the world. The camera maps the graded
image and outlines to these colors before the screen HUD. Texture and screen overlays
can add other colors through blending. Palette entries use RGB channels from 0 to 1.
The image keeps its own alpha.

In the Inspector, open **Palette**, click **Start with black and white**, edit the two
swatches and add colors as needed. Click **Clear palette** to use **Color Levels** again.
From a script, assign an empty array or null. Reading `Palette`
returns a copy. Assign the array back after editing it.

```csharp
var camera = Camera.Main;
if (camera != null)
{
    camera.OverridePost = true;
    camera.Outline = 1;
    camera.OutlineWidth = 2;
    camera.InkColor = new Color(.09f, .08f, .17f);
    camera.Palette = new[]
    {
        camera.InkColor,
        new Color(.26f, .34f, .47f),
        new Color(.72f, .56f, .45f),
        new Color(1f, .91f, .72f)
    };
    camera.Dither = .5f;
}
```

## Dither

`float Dither { get; set; }`

Choose a strength from 0 (the default) to 1. Dithering requires a palette or at least two color levels. With a custom palette,
0 selects the closest color. Higher values mix in the second closest color using a
4 by 4 pattern on the camera grid. With orthographic grid snapping enabled, the pattern
stays aligned to the world as you pan. With Color Levels enabled, the same control softens
gradients between adjacent levels.

## PixelZoom

`float PixelZoom { get; set; }`

Polyx uses a logical pixel grid in orthographic views and in perspective views
with texel splatting off. Set zoom from 1 to 16 to crop the displayed area
while keeping each world texel the same size. Zoom defaults to 1.

Set **Pixel rows**, **Grid fit** and **Pixel columns** for the whole graphics
profile under [Project Settings → Graphics](../Editor/Project-Settings.md#graphics).
Adaptive columns favor an integer scale. Locked framing centers the requested
grid with bars when needed. Fill covers the output and may give adjacent pixels
different widths.

## PixelSnapping

`bool PixelSnapping { get; set; }`

Defaults to true on each Polyx camera. Set `camera.PixelSnapping = false;` to use
continuous positions for this view, including the orthographic lens, object pivots,
particles, local lights and world UI. This also bypasses mesh snap groups and yaw steps.
The grid resolution, texel splatting, animation pose rate and other cameras stay unchanged.
A low-resolution grid can still show discrete pixel steps.

Use `PixelSnapping` to read the saved preference. `GridSnapped` tells you whether the
orthographic lens is currently snapped. Perspective lenses stay centered even when the
camera snaps object motion at each pivot's depth.

## SmoothPan

`bool SmoothPan { get; set; }`

`bool SnapDuringTurns { get; set; }`

These settings apply when [PixelSnapping](#pixelsnapping) is on in orthographic Polyx.
Turning snapping off preserves both preferences. `SmoothPan` defaults to true and moves
the final crop in output-pixel steps at integer scale. False advances the view by whole
logical pixels. At 1x both modes look the same. Enlarge Game or reduce **Pixel rows** in Graphics
to reach 2x. The orthographic grid rounds positions along the camera's right, up and
forward axes. During a continuous turn the camera pauses its own snapping unless you set
`SnapDuringTurns`. Objects continue to snap. Use [MeshRenderer](MeshRenderer.md) for snap groups.

World particles, local lights, world canvases and UI following a world target use the
camera's grid as well. Screen HUD layout and the simulation keep their own coordinates.

## Grid diagnostics

These properties are read-only. For example, a 1920 by 1080 camera at 270 rows, adaptive fit,
1x zoom, smooth pan and no effects shows 480 by 270 logical pixels at 4x. Its 482 by 272
raster reserves one spare texel on each side. Enabling a two-pixel outline increases the
raster to 486 by 276 and keeps the same framing.

| Property | Meaning |
| --- | --- |
| `int LogicalWidth` and `int LogicalHeight` | Grid dimensions before crop and padding |
| `int RasterWidth` and `int RasterHeight` | Actual dimensions including any extra filter and pan pixels |
| `Rect RasterCropUV` | Visible normalized rectangle in the raster, measured from the bottom left |
| `float WorldUnitsPerPixel` | Orthographic grid spacing. Zero outside orthographic grid modes |
| `float PixelScale` | Vertical output pixels per displayed logical pixel |
| `bool GridSnapped` | The orthographic camera is currently snapped to the grid |
| `bool ReducedResolution` | The output is smaller than the visible grid |

## PoseRate

`int PoseRate { get; set; }`

Zero uses the live pose. A Polyx camera can hold a character's evaluated bones, morphs and
attached props at 1 to 120 samples per second during Play. Each rate keeps its first pose per
world-time interval. A portrait camera with `PoseRate = 0` still sees the live pose. Seeking resets the held
pose. The setting leaves animation event timing, root motion and physics unchanged.

```csharp
var camera = Camera.Main;
if (camera != null && Graphics.Pipeline == GraphicsPipeline.Polyx)
{
    camera.PoseRate = 12;
}
```

## WallFade

`float WallFade { get; set; }`

`int RevealMask { get; set; }`

`int WallMask { get; set; }`

On a Polyx camera, set `WallFade` from 0 (off) to 1 (fully open). Set `Reveal` on each mesh renderer
to `PolyxReveal.Target` for characters and `PolyxReveal.Blocker` for walls. Filter each
role by its layer mask. Both masks default to -1, all layers, and respect `CullingMask`.

Generated surface shaders use the same ordered cutout across walls closer than a target's
front bounds. The camera protects a circle around each of the first eight eligible projected
mesh bounds. Keep the protected bounds compact. A target crossing the near plane can lose
its reveal. Physics queries and sun shadows continue to use solid walls. Use an independent
camera layer for [ink](#outline) on a fading wall.

## TexelSplatting

`bool TexelSplatting { get; set; }`

Texel splatting is on by default for both Polyx projections. Each camera
saves its own toggle. Rasterized and Ray-tracing return `false` and ignore writes.
In those pipelines, `ProbeStatus` is `Disabled` and `ProbeOrigin` is zero.
The Polyx editor Scene view also skips splatting.

- **Orthographic** keeps the [pixel grid](#pixelzoom) and the camera's snapping and pan settings.
  The probe sees static meshes at the same depth as the camera. Switching splatting off
  leaves the grid and camera movement unchanged.
- **Perspective** keeps the lens centered. Motion snapping uses each pivot's depth when enabled.
  Splatting uses output pixels. Switch it off for the low-resolution grid.

A probe captures six views of static surfaces. Each captured texel projects into the camera
as a small depth-tested patch. Configure **Probe resolution** and **Probe spacing**
under [Project Settings → Graphics](../Editor/Project-Settings.md#graphics).
Resolution ranges from 16 to 512 texels per face edge (default 128). Spacing
ranges from 0.01 to 100 world units between capture centers (default 1). The probe stays put until the eye passes 55% of
one cell on an axis. A smaller cell reduces parallax and causes more frequent recaptures.

Static, opaque meshes that write depth can use any material shader, including custom
surface and vertex/fragment programs. Explicit snap groups also qualify. No separate depth
pass is required. Animated meshes, physics actors, participating wall blockers and transparent
surfaces continue through the camera's regular draw with their own materials.

The probe captures the closest surface. The camera renders participating meshes with their
forward shaders each frame. A patch takes its color from the projected center in this view,
so camera-dependent highlights and time-based effects use current inputs. The camera checks
depth at the center and each covered pixel. Ordinary geometry fills gaps and rejected samples.
Check thin rails and nearly coincident surfaces while moving the camera. Set `TexelSplatting`
to false to skip the probe and extra camera pass without changing shaders.

`TexelProbeStatus ProbeStatus { get; }`

`Vector3 ProbeOrigin { get; }`

Read after rendering to diagnose this camera. `Captured` and `Reused` indicate a valid
`ProbeOrigin`. `Disabled`, `NoDepth`, `Unsupported` and `NoStaticMeshes` indicate conventional
geometry. For a texture camera, enable the target's depth buffer. A custom shader on a
participating mesh triggers a fresh probe capture each frame because it can animate
vertices or visibility. Render Textures on static meshes also prevent reuse. Lights, shadows,
reflections and the sky do not, because the probe only stores depth.

## FieldOfView

`float FieldOfView { get; set; }`

Vertical field of view in degrees. A value outside 1 to 179 is moved to the nearest limit.

## NearClipPlane

`float NearClipPlane { get; set; }`

Distance from the camera to the near plane in metres. Defaults to 0.1. During Play, set a positive distance smaller than `FarClipPlane`.

## FarClipPlane

`float FarClipPlane { get; set; }`

Distance to the far plane in metres. Defaults to 500. During Play, set a distance greater than `NearClipPlane`. Invalid clip distances raise `InvalidOperationException`.

## Aspect

`float Aspect { get; }`

Width of the visible camera rectangle divided by its height, excluding aspect bars.

## Forward

`Vector3 Forward { get; }`

World direction the camera looks along. Cameras face local +Z, matching [Transform.Forward](Transform.md#forward). At zero rotation, +X appears to the right and +Y appears above center. Use `camera.transform.LookAt(target)` to aim at a world position.

## ViewMatrix

`Matrix4x4 ViewMatrix { get; }`

Transforms world positions into camera space. Visible points have negative camera-space Z.

## ProjectionMatrix

`Matrix4x4 ProjectionMatrix { get; }`

Returns the perspective or orthographic projection from camera space to clip space. For pixel coordinates, use `WorldToScreenPoint`, which handles the perspective divide. To build one from your own values, use [Matrix4x4.Perspective](Matrix4x4.md#perspective).

## WorldToScreenPoint

`Vector3 WorldToScreenPoint(Vector3 world)`

Projects a world position to Game pixels X and Y. Z is signed distance along the viewing direction in metres. Negative depth indicates a point behind the camera. Perspective projection at zero depth throws `InvalidOperationException`.

## ScreenToWorldPoint

`Vector3 ScreenToWorldPoint(Vector3 point)`

`Vector3 ScreenToWorldPoint(Vector2 point, float depth)`

Returns the world position at the specified Game pixels. Supply the distance along the camera's forward axis in metres as `point.Z` or `depth`.

## ScreenPointToRay

`Ray ScreenPointToRay(Vector2 point)`

Returns a world-space [Ray](Ray.md) starting on the near plane at the supplied Game pixels. Pass it to [Physics.Raycast](Physics.md#raycast) to pick an object.

## IsVisible

`bool IsVisible(Bounds bounds)`

Tests a world-space axis-aligned box against the six camera planes. Returns false when a plane excludes the whole box. Objects hidden behind other geometry can still pass this test. A negative size throws `InvalidOperationException`.

## MakeMain

`void MakeMain()`

Makes this camera the [main camera](#main) that Game shows. An inactive or texture-only camera throws `InvalidOperationException`.

## Projection

`CameraProjection Projection { get; set; }`

[Perspective or orthographic](CameraProjection.md). New camera components default to
`Perspective`. A new scene in a Polyx project starts with an `Orthographic` main
camera at size 2.5. A new Polyx project's initial graphics profile uses 180 rows.
Switching profiles preserves the camera's projection and lens. Switching projection
keeps `FieldOfView` and `OrthographicSize`.

## Orthographic

`bool Orthographic { get; set; }`

Shortcut for `Projection`. True selects `Orthographic`, false `Perspective`.

## OrthographicSize

`float OrthographicSize { get; set; }`

Half the orthographic height in metres before pixel zoom. The default 5 shows ten metres vertically at 1x zoom. Must be positive.

## AspectMode

`CameraAspect AspectMode { get; set; }`

Fixed [proportions](CameraAspect.md) of the image, or `Automatic` to fill the viewport. That is the default. The engine centers the fitted image inside the viewport.

## CustomAspect

`float CustomAspect { get; set; }`

Width divided by height, used when `AspectMode` is `Custom`. Defaults to 16:9. Must be positive.

## ViewportRect

`Rect ViewportRect { get; set; }`

Part of the screen or texture that this camera fills, as fractions in X, Y, width, height order from the top left. Defaults to (0, 0, 1, 1). Both dimensions must be positive and the rectangle must fit inside the target.

```csharp
// Inside Start, assign the second camera to a public Camera field named other.
var first = Camera.Main;
first.ViewportRect = new Rect(0, 0, .5f, 1);
other.RenderMode = CameraRenderMode.Always;
other.ViewportRect = new Rect(.5f, 0, .5f, 1);
```

## PixelRect

`Rect PixelRect { get; }`

The area after aspect fitting. It can still contain bars from the pixel grid.

## ContentRect

`Rect ContentRect { get; }`

The displayed image in screen or texture pixels, excluding aspect and grid bars.
Use this rectangle for HUD alignment. Screen conversions and rays account for the final
pan and zoom crop. Raycasts still query the simulation, including walls with a visual cutout.

## ContainsScreenPoint

`bool ContainsScreenPoint(Vector2 point)`

Tells whether a pixel position lies in this camera's image. Points on the bars around the image do not count.

## RequestVisualPick

`bool RequestVisualPick(Vector2 screenPoint)`

During Play, request the mesh under one pixel of this camera's next draw. Use the same
top-left pixel coordinates as `WorldToScreenPoint`. The request returns false for a bar,
an inactive view or an unavailable texture target. Each request replaces any earlier request
on the camera. A manual texture camera still needs a call to [Render](#render).

The selection pass uses this camera's culling mask, pose, level of detail and final pixel
crop. Generated surface shaders also apply their cutouts and Polyx wall fade. A shader
without a selection pass uses the mesh silhouette. The result identifies the nearest
selectable surface at the pixel center, before post processing, UI or other cameras.
Blending and multisample edge coverage can show more than one surface in the final image.

## TryGetVisualPick

`bool TryGetVisualPick(out GameObject hit)`

Call this in later frames. It returns false while waiting or when there is no request.
A completed result returns true once. A miss or a destroyed object gives a null `hit`.
Switching scenes clears pending picks.

Inside `Update`, poll before submitting another request.

```csharp
var camera = Camera.Main;
if (camera == null) return;
if (camera.TryGetVisualPick(out var hit) && hit != null)
{
    Debug.Log(hit.Name);
}
if (Input.GetMouseButtonDown(MouseButton.Left))
{
    camera.RequestVisualPick(Input.MousePosition);
}
```

## ScreenToViewportPoint

`Vector2 ScreenToViewportPoint(Vector2 point)`

Converts pixels to a position in the image, from (0, 0) at the top left to (1, 1) at the bottom right.

## ViewportToScreenPoint

`Vector2 ViewportToScreenPoint(Vector2 point)`

Converts a position in the image to pixels.

## WorldToViewportPoint

`Vector3 WorldToViewportPoint(Vector3 world)`

Like `WorldToScreenPoint`, with X and Y as a position in the image. Z is the signed forward distance in metres.

## ViewportToWorldPoint

`Vector3 ViewportToWorldPoint(Vector3 point)`

Returns the world position at X and Y in the image and Z metres along the camera's forward axis.

## ViewportPointToRay

`Ray ViewportPointToRay(Vector2 point)`

Like `ScreenPointToRay`, with a position in the image. The ray starts at the near plane. Orthographic rays are parallel.

## RenderMode

`CameraRenderMode RenderMode { get; set; }`

Decides [when the camera renders](CameraRenderMode.md). Defaults to `MainOnly`. The main camera cannot change to `RenderTexture`. Make another camera the main one first.

## Depth

`float Depth { get; set; }`

Order of the cameras that share a destination. Lower values render first and hierarchy order breaks ties. Defaults to 0. Use a negative depth to render earlier.

## ClearFlags

`CameraClearFlags ClearFlags { get; set; }`

What the camera [clears before it draws](CameraClearFlags.md), inside its fitted rectangle. New Rasterized and Ray-tracing scenes select `Skybox`. A standalone camera defaults to `SolidColor`. Untouched output starts black each frame.

## BackgroundColor

`Color BackgroundColor { get; set; }`

Color behind the scene with `SolidColor`, and with `Skybox` when the sky is missing. Defaults to a gray of 0.5. Each channel must be between 0 and 1.

## OverrideEnvironment

`bool OverrideEnvironment { get; set; }`

Defaults to false. A linked [Lighting asset](../Editor/Lighting.md) supplies the sky, diffuse and specular intensity and fog. Set this property to true to use the camera sky, daylight and fog instead. The camera keeps its own clear mode, viewpoint, post effects and exposure. Scene lights and baked surfaces remain shared.

## Skybox

`Skybox Skybox { get; set; }`

The camera’s [Skybox](Skybox.md) asset for `CameraClearFlags.Skybox`, or null. Use [RenderSettings.Skybox](RenderSettings.md#scene-environment) for a linked scene.

## CullingMask

`int CullingMask { get; set; }`

Object layers that the camera draws, as bits. The default -1 includes all 32 layers. Combine layers with [LayerMask.GetMask](LayerMask.md#getmask). The geometric `IsVisible` test is independent of the mask.

## FrustumCulling

`bool FrustumCulling { get; set; }`

Skips meshes outside the view. Defaults to true. False submits them as well. Layer filtering and active state still apply.

## TargetTexture

`RenderTexture TargetTexture { get; set; }`

The [RenderTexture](RenderTexture.md) that receives the image when `RenderMode` is `RenderTexture`. A missing target skips the camera. A Render Texture is a [Texture](Texture.md) and can be passed to `Material.SetTexture`.

## Render

`void Render()`

Requests a refresh of the assigned target during the next render pass. It requires an active texture camera during Play. Cameras sharing the target refresh together. See [Game](../Editor/Game.md#camera-feeds) for scheduling and feedback.

## See also

[RenderTexture](RenderTexture.md) · [Skybox](Skybox.md) · [Game](../Editor/Game.md#cameras) · [C# behaviours](../Scripting/Behaviours.md)
