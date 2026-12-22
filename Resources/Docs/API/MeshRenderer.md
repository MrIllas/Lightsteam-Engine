# MeshRenderer

**Namespace**  `Lightsteam`
**Inherits**  [Component](Component.md)

Draws the assigned [Mesh](Mesh.md) with the owner's [Material](Material.md). Use `enabled` to control visibility. Assign meshes in the Inspector or during Play.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
var renderer = gameObject.GetComponent<MeshRenderer>();
if (renderer?.Mesh != null) Debug.Log(renderer.Bounds.Size);
```

## Constructor

`MeshRenderer()`

The default constructor creates an unbound wrapper. Use gameObject.GetComponent<MeshRenderer>() to access an attached component.

## Mesh

`Mesh Mesh { get; set; }`

The mesh used by this renderer. Assign another mesh to change the geometry or null to clear it. A model's UUID differs from its mesh asset UUID.

## Bounds

`Bounds Bounds { get; }`

The world-space axis-aligned box enclosing the assigned mesh using the current transform. Pass this [Bounds](Bounds.md) to [Camera.IsVisible](Camera.md#isvisible) for a frustum test.

## See also

[Mesh](Mesh.md) · [C# behaviours](../Scripting/Behaviours.md)
