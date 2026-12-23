# MeshCollider

**Namespace**  `Lightsteam`
**Inherits**  [Collider](Collider.md)

Uses both sides of the triangles in the object's current [MeshRenderer.Mesh](MeshRenderer.md#mesh). A missing or unassigned mesh yields no hits. The collider keeps working when the renderer is hidden. A dynamic [Rigidbody](Rigidbody.md) always uses the convex hull, which fills holes and hollows. Combine several simple colliders when a moving object needs a hollow shape. Newly created Cylinder, Plane and Quad primitives include this shape.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
if (gameObject.GetComponent<MeshRenderer>()?.Mesh != null &&
    gameObject.GetComponent<MeshCollider>() == null)
    gameObject.AddComponent<MeshCollider>();
```

## Constructor

`MeshCollider()`

Creates an unbound wrapper. Obtain an attached shape with `gameObject.AddComponent<MeshCollider>()` or `GetComponent<MeshCollider>()`.

## Convex

`bool Convex { get; set; }`

Uses the convex hull of the mesh instead of its triangles. Defaults to false. New Cylinder primitives turn it on. The Console shows a warning when a dynamic body uses the hull of a collider that has this off.

## See also

[Collider](Collider.md) · [MeshRenderer](MeshRenderer.md) · [Physics](Physics.md) · [RaycastHit](RaycastHit.md)
