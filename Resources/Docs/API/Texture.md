# Texture

**Namespace**  `Lightsteam`
**Inherits**  [Resource](Resource.md)

An imported texture resource used by shader samplers and gizmo icons. Assign an asset in the Inspector or find it by resource ID. Include dynamically chosen textures in exports.

## Example

Inside a class derived from `Behaviour` with `using Lightsteam;` in the file.

```csharp
public Texture albedo;
public override void Start()
{
    gameObject.GetComponent<MeshRenderer>()?.Material?.SetTexture("albedo", albedo);
}
```

## Find

`static Texture Find(string id)`

Returns the Texture registered under id, or null if no compatible resource is registered.

## See also

[Material.GetTexture](Material.md#gettexture) · [Resource.FindAll](Resource.md#findall) · [C# behaviours](../Scripting/Behaviours.md)
