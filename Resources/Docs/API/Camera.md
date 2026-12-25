# Camera

**Namespace**  `Lightsteam`
**Inherits**  [Component](Component.md)

A viewpoint attached to a scene object. The main camera supplies the Game view. Projection methods use [Screen](Screen.md) pixels measured from the top left. They include transform changes made earlier in the same callback.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
var camera = Camera.Main;
var mouse = Input.MousePosition;
if (camera != null && mouse.X >= 0 && Input.GetMouseButtonDown(MouseButton.Left))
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

Width of the Game image divided by its height.

## Forward

`Vector3 Forward { get; }`

World direction the camera looks along. At identity this is negative Z, opposite the object's [Transform.Forward](Transform.md#forward).

## ViewMatrix

`Matrix4x4 ViewMatrix { get; }`

Transforms world positions into camera space. Visible points have negative camera-space Z.

## ProjectionMatrix

`Matrix4x4 ProjectionMatrix { get; }`

Returns the perspective projection from camera space to clip space. For pixel coordinates, use `WorldToScreenPoint`, which handles the perspective divide. To build one from your own values, use [Matrix4x4.Perspective](Matrix4x4.md#perspective).

## WorldToScreenPoint

`Vector3 WorldToScreenPoint(Vector3 world)`

Projects a world position to Game pixels X and Y. Z is signed distance along the viewing direction in metres. Negative depth indicates a point behind the camera. Projection at zero depth throws `InvalidOperationException`.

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

Makes this camera the [main camera](#main) that Game shows. An inactive camera throws `InvalidOperationException`.

## See also

[GameObject](GameObject.md) · [C# behaviours](../Scripting/Behaviours.md)
