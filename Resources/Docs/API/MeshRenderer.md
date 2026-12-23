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

## Material

`Material Material { get; set; }`

Reading this property creates a private copy of the assigned [Material](Material.md) on first use. Later reads return that same instance. It returns null when no material is available. Replace the assignment or remove the renderer to release its copy.

```csharp
var renderer = gameObject.GetComponent<MeshRenderer>();
var paint = renderer?.Material;
if (paint != null && paint.HasProperty("color"))
    paint.Color = Color.Red;
```

## SharedMaterial

`Material SharedMaterial { get; set; }`

Returns the current material without copying it. Changes affect all renderers using that instance during Play. After reading `Material`, this renderer's current material is its private copy. Assigning either property replaces the current binding. Assign null to clear it.

## Bounds

`Bounds Bounds { get; }`

The world-space axis-aligned box enclosing the assigned mesh using the current transform. Pass this [Bounds](Bounds.md) to [Camera.IsVisible](Camera.md#isvisible) for a frustum test.

## See also

[Mesh](Mesh.md) · [C# behaviours](../Scripting/Behaviours.md)
