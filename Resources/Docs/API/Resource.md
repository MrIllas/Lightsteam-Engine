# Resource

**Namespace**  `Lightsteam`
**Inherits**  System.Object

A registered asset identified by UUID. Use typed fields for assets known at authoring time. Dynamic lookups need explicit inclusion in build settings if no saved dependency includes the asset.

## Example

Inside a class derived from `Behaviour` with `using Lightsteam;` in the file.

```csharp
public Resource asset;
public override void Start()
{
    if (asset != null) Debug.Log(Resource.Find(asset.Id)?.Id);
}
```

## Id

`string Id { get; }`

Stable identifier used for lookup and saved references.

## Name

`string Name { get; }`

Display name of the registered asset. Names can repeat. Use `Id` for persistent references. Throws `InvalidOperationException` when the asset no longer exists.

## FindAll

`static T[] FindAll<T>() where T : Resource`

Returns an array of registered runtime resources matching `T`, such as `Resource.FindAll<Mesh>()`. The player can only enumerate assets included in its build. Editor documents are excluded.

## Find

`static Resource Find(string id)`

Returns the Resource registered under id, or null if no compatible resource is registered.

## Operators

`static bool operator ==(Resource a, Resource b)`

`static bool operator !=(Resource a, Resource b)`

Two references to the same asset are equal, even when they come from different calls.

## GetHashCode

`int GetHashCode()`

Returns a hash of the Id.

## Equals

`bool Equals(object other)`

Returns true when the other object is a Resource with the same Id.

## See also

[Mesh](Mesh.md) · [Texture](Texture.md) · [RenderTexture](RenderTexture.md) · [Skybox](Skybox.md) · [Material](Material.md) · [Shader](Shader.md) · [Prefab](Prefab.md)
