# Gizmos

**Namespace**  `Lightsteam`
**Inherits**  System.Object

Use `OnDrawGameGizmos` for drawings and interactive handles visible to players in Game and all exports. `OnDrawGizmos` and `OnDrawGizmosSelected` draw interactive controls in Scene. `Update`, `WorldUpdate`, `WorldLateUpdate` and `LateUpdate` draw in Scene only and ignore handle input. Assign the returned value to keep edits. An optional id stabilizes a handle when call order changes. Outside these callbacks, drawing has no effect and a handle returns the value it received.

## Example

Inside a class derived from `Behaviour` with `using Lightsteam;` in the file.

```csharp
public float radius = 2f;
public override void OnDrawGizmosSelected()
{
    radius = Gizmos.RadiusHandle(transform.Position, radius);
    Gizmos.DrawWireSphere(transform.Position, radius);
}
```

## Color

`static Color Color { get; set; }`

Drawing color for subsequent commands in this callback. Defaults to white. Setting it outside a drawing callback has no effect. The same applies to `Matrix`, `DepthTest` and `LineWidth`.

## Matrix

`static Matrix4x4 Matrix { get; set; }`

Coordinate transform for drawing. Defaults to identity. Use transform.LocalToWorldMatrix for local points. A projection matrix throws `InvalidOperationException`.

## DepthTest

`static bool DepthTest { get; set; }`

Enables depth testing for geometry. Defaults to true.

## LineWidth

`static float LineWidth { get; set; }`

Stroke width in pixels. Defaults to one. Zero or less draws no lines.

## DrawLine

`static void DrawLine(Vector3 from, Vector3 to)`

Draws a line between two points.

## DrawRay

`static void DrawRay(Vector3 origin, Vector3 direction)`

Draws from origin to origin plus direction. Direction includes length.

## DrawSphere

`static void DrawSphere(Vector3 center, float radius)`

Draws a solid sphere centered at center with the given radius.

## DrawCube

`static void DrawCube(Vector3 center, Vector3 size)`

Draws a solid box using full dimensions along each axis.

## DrawWireSphere

`static void DrawWireSphere(Vector3 center, float radius)`

Outlines a sphere of the specified radius.

## DrawWireCube

`static void DrawWireCube(Vector3 center, Vector3 size)`

Outlines a box using full dimensions.

## DrawFrustum

`static void DrawFrustum(Vector3 position, Quaternion rotation, float verticalFov, float nearPlane, float farPlane, float aspect)`

Draws a camera volume along local +Z. Supply vertical field of view in degrees, clipping distances and width divided by height. Nothing is drawn for impossible values, such as a far plane before the near plane.

## DrawArc

`static void DrawArc(Vector3 center, Vector3 normal, Vector3 from, float degrees, float radius)`

Draws a signed angle in degrees from the starting direction around normal, at the given radius. Nothing is drawn when the radius is zero or less, or when `from` is parallel to `normal`.

## DrawBezier

`static void DrawBezier(Vector3 start, Vector3 control1, Vector3 control2, Vector3 end)`

Draws a cubic curve between endpoints that bends toward the two control points. All four points are positions.

## DrawMesh

`static void DrawMesh(Mesh mesh, Vector3 position, Quaternion rotation, Vector3 scale)`

Draws the mesh with the supplied pose and scale. Null meshes are skipped.

## DrawIcon

`static void DrawIcon(Vector3 position, Texture texture, float pixels = 24)`

Draws a texture at a 3D position at the specified pixel size. Null textures are skipped.

## DrawText

`static void DrawText(Vector2 pixels, string text)`

Places text at a pixel offset from the upper left of the view that is drawn, Scene or Game.

## DrawLabel

`static void DrawLabel(Vector3 position, string text)`

Anchors text to a 3D position. It is hidden while the position is outside the view.

## PositionHandle

`static Vector3 PositionHandle(Vector3 position, Quaternion rotation = default, string id = null)`

Returns the edited position along axes oriented by rotation. The default rotation uses the world axes.

## RotationHandle

`static Quaternion RotationHandle(Quaternion rotation, Vector3 position, string id = null)`

Returns the edited quaternion from a handle centered at position.

## ScaleHandle

`static Vector3 ScaleHandle(Vector3 scale, Vector3 position, Quaternion rotation = default, string id = null)`

Returns the edited scale vector for the specified position and orientation.

## RadiusHandle

`static float RadiusHandle(Vector3 center, float radius, string id = null)`

Returns the edited nonnegative radius around center.

## Slider

`static Vector3 Slider(Vector3 position, Vector3 direction, string id = null)`

Returns the position constrained to movement along direction. A zero direction leaves the position unchanged.

## Button

`static bool Button(Vector3 position, float pixels = 8, string id = null)`

Returns true on release over the handle. `pixels` is the radius of the button.

## FreeMoveHandle

`static Vector3 FreeMoveHandle(Vector3 position, string id = null)`

Returns a position moved in the camera plane.

## See also

[Matrix4x4](Matrix4x4.md) · [Scene gizmos](../Scripting/Gizmos.md)
