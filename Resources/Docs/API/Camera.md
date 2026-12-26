# Camera

**Namespace**  `Lightsteam`
**Inherits**  [Component](Component.md)

A viewpoint attached to a scene object. The Game view combines active screen cameras. Projection methods use pixels measured from the top left of the entire screen or target texture. Once the engine binds a view for input, its projection stays fixed through the draw for that frame.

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

World direction the camera looks along. At identity this is negative Z, opposite the object's [Transform.Forward](Transform.md#forward).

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

Set `CameraProjection Projection` to `Perspective` or `Orthographic`. The `bool Orthographic` shortcut changes the same setting. `float OrthographicSize` is half the visible height in world units. The default 5 shows ten units vertically. Switching projections retains both lens settings.

## AspectMode

`CameraAspect AspectMode` accepts `Automatic`, `Widescreen16x9`, `Widescreen16x10`, `Standard4x3`, `Ultrawide21x9`, `Square` or `Custom`. Set `float CustomAspect` to a positive width divided by height. The engine centers the fitted image inside the viewport.

## ViewportRect

`Rect ViewportRect` is the normalized destination rectangle in X, Y, width, height order. Both dimensions must be positive and the rectangle must fit inside the target. `Rect PixelRect` returns the fitted area in pixels. Use it for HUD layout and input.

```csharp
// Inside Start, assign the second camera to a public Camera field named other.
var first = Camera.Main;
first.ViewportRect = new Rect(0, 0, .5f, 1);
other.RenderMode = CameraRenderMode.Always;
other.ViewportRect = new Rect(.5f, 0, .5f, 1);
```

- `bool ContainsScreenPoint(Vector2 point)` excludes the bars around the image.
- `Vector2 ScreenToViewportPoint(Vector2 point)` and `Vector2 ViewportToScreenPoint(Vector2 point)` convert between target pixels and normalized view coordinates.
- `Vector3 WorldToViewportPoint(Vector3 world)` and `Vector3 ViewportToWorldPoint(Vector3 point)` keep signed forward distance in Z.
- `Ray ViewportPointToRay(Vector2 point)` starts at the near plane. Orthographic rays are parallel.

## RenderMode

`CameraRenderMode RenderMode` chooses `MainOnly`, `Always` or `RenderTexture`. Cameras sharing a destination render in ascending `float Depth` order, with hierarchy order breaking ties. Use a negative depth to render earlier.

## ClearFlags

`CameraClearFlags ClearFlags` applies inside this camera's fitted rectangle. `SolidColor` uses `Color BackgroundColor`. `Skybox` draws the assigned `Skybox Skybox` with that color as fallback. Both clear depth. `DepthOnly` keeps earlier colors and clears depth. `DontClear` keeps both. Untouched output starts black each frame.

## CullingMask

`int CullingMask` selects object layers by bit, with -1 including all 32 layers. Set `bool FrustumCulling` to false to submit meshes outside the frustum as well. Layer filtering and active state still apply. The geometric `IsVisible` test is independent of the mask.

## TargetTexture

Assign a Library Render Texture to `RenderTexture TargetTexture` and choose `CameraRenderMode.RenderTexture`. A missing target skips the camera. A Render Texture is a [Texture](Texture.md) and can be passed to `Material.SetTexture`. Resolve assets by UUID with `RenderTexture.Find(id)` or `Skybox.Find(id)`.

## Render

`void Render()` requests a refresh of the assigned target during the next render pass. It requires an active texture camera during Play. Cameras sharing the target refresh together. See [Game](../Editor/Game.md#camera-feeds) for scheduling and feedback.

## See also

[GameObject](GameObject.md) · [C# behaviours](../Scripting/Behaviours.md)
