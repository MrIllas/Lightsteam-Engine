# RaycastHit

**Namespace**  `Lightsteam`
**Inherits**  System.ValueType

Details of a successful [Physics](Physics.md) query. Read the output only if the query reported a hit. Reacquire references after a scene change.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
if (Physics.Raycast(transform.Position, transform.Forward, out var hit, 12))
{
    Debug.Log(hit.GameObject.Name);
    Debug.DrawRay(hit.Point, hit.Normal, Color.Green, 1);
}
```

## GameObject

`GameObject GameObject { get; }`

Scene object containing the hit geometry. Null after a scene change.

## Transform

`Transform Transform { get; }`

Spatial component of the hit object.

## Collider

`Collider Collider { get; }`

The specific shape hit by a collider query. Explicit renderer queries return null.

## Point

`Vector3 Point { get; }`

Intersection point in world space.

## Normal

`Vector3 Normal { get; }`

World-space unit surface normal. For double-sided triangles the normal faces the incoming ray.

## Distance

`float Distance { get; }`

Distance from the ray origin to the hit point in metres. A shape cast returns how far the shape moved.

## TriangleIndex

`int TriangleIndex { get; }`

Zero-based triangle index for mesh hits, or -1 for other shapes.

## TextureCoord

`Vector2 TextureCoord { get; }`

Interpolated texture UV at the mesh hit point, or zero for other shapes.

## See also

[Ray](Ray.md) · [Physics](Physics.md) · [RaycastTarget](RaycastTarget.md) · [Collider](Collider.md)
