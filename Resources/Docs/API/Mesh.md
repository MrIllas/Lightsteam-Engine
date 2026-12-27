# Mesh

**Namespace**  `Lightsteam`
**Inherits**  [Resource](Resource.md)

A mesh resource, often a subasset of an imported model. Assign a mesh to a typed Inspector field. The model's own ID is different from the mesh ID.

## Example

Inside a class derived from `Behaviour` with `using Lightsteam;` in the file.

```csharp
public Mesh shape;
public override void OnDrawGizmos()
{
    Gizmos.DrawMesh(shape, transform.Position, Quaternion.Identity, new Vector3(1, 1, 1));
}
```

## Find

`static Mesh Find(string id)`

Returns the Mesh registered under id, or null if no compatible resource is registered.

## See also

[MeshRenderer.Mesh](MeshRenderer.md#mesh) · [Static levels of detail](MeshRenderer.md#setlods) · [Resource.FindAll](Resource.md#findall) · [C# behaviours](../Scripting/Behaviours.md)
