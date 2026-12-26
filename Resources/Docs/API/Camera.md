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

`CameraProjection Projection { get; set; }`

[Perspective or orthographic](CameraProjection.md). Defaults to `Perspective`. Switching keeps `FieldOfView` and `OrthographicSize`.

## Orthographic

`bool Orthographic { get; set; }`

Shortcut for `Projection`. True selects `Orthographic`, false `Perspective`.

## OrthographicSize

`float OrthographicSize { get; set; }`

Half the visible height in metres for an orthographic camera. The default 5 shows ten metres vertically. Must be positive.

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

The fitted area in pixels, without the bars that `AspectMode` leaves. Use it for HUD layout and input.

## ContainsScreenPoint

`bool ContainsScreenPoint(Vector2 point)`

Tells whether a pixel position lies in this camera's image. Points on the bars around the image do not count.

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

What the camera [clears before it draws](CameraClearFlags.md), inside its fitted rectangle. Defaults to `SolidColor`. Untouched output starts black each frame.

## BackgroundColor

`Color BackgroundColor { get; set; }`

Color behind the scene with `SolidColor`, and with `Skybox` when the sky is missing. Defaults to a gray of 0.5. Each channel must be between 0 and 1.

## Skybox

`Skybox Skybox { get; set; }`

The [Skybox](Skybox.md) asset for `CameraClearFlags.Skybox`, or null.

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
