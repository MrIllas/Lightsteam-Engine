# MaterialAsset

**Namespace**  `Lightsteam`
**Inherits**  [Resource](Resource.md)

A registered material resource. Assign a material to a `MaterialAsset` field in the Inspector, then set the [Material](Material.md) component's `Asset` to use it on an object. Each object's runtime parameters can be edited independently.

## Example

Inside a `Behaviour` with `using Lightsteam;` in the file.

```csharp
public MaterialAsset paint;
public override void Start()
{
    var surface = gameObject.GetComponent<Material>();
    if (surface != null && paint != null) surface.Asset = paint;
}
```

## Find

`static MaterialAsset Find(string id)`

Returns the material registered under the asset UUID, or null if the ID is missing or belongs to a different resource type. Include dynamically chosen materials in Build Settings when no saved dependency includes them.

## See also

[Resource](Resource.md) · [Material](Material.md) · [MeshRenderer](MeshRenderer.md)
