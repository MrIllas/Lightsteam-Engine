# RaycastTarget

**Namespace**  `Lightsteam`
**Underlying type**  int

Selects which geometry [Physics](Physics.md) tests. Mesh queries use active MeshRenderer components and can hit objects without colliders.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
var ray = new Ray(transform.Position, transform.Forward);
if (Physics.Raycast(ray, out var hit, target: RaycastTarget.MeshTriangles))
    Debug.Log(hit.TriangleIndex);
```

## Colliders

`Colliders = 0`

Default. Tests enabled query colliders and applies the trigger policy.

## MeshBounds

`MeshBounds = 1`

Tests each renderer's world-space axis-aligned box. Empty corners can produce hits.

## MeshTriangles

`MeshTriangles = 2`

Tests the mesh's triangles on both sides. Returns the nearest triangle on each matching renderer.

## See also

[Physics](Physics.md) · [MeshRenderer](MeshRenderer.md) · [RaycastHit](RaycastHit.md)
