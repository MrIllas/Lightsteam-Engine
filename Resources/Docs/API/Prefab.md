# Prefab

**Namespace**  `Lightsteam`
**Inherits**  [Resource](Resource.md)

A reusable hierarchy stored as a `.prefab` asset. Create one from the Hierarchy and assign it to a script field in the Inspector. Saved field references include the prefab and its dependencies in an export. For lookups by ID alone, add the asset to the build's explicit resources.

## Example

```csharp
using Lightsteam;

public sealed class Spawner : Behaviour
{
    public Prefab template;
    public override void Start()
    {
        if (template == null) return;
        var copy = Instantiate(template, transform.Position, Quaternion.Identity);
        Destroy(copy, 5f);
    }
}
```

## Find

`static Prefab Find(string id)`

Returns the registered prefab with this UUID or null. Instantiation creates a runtime copy. Editing or destroying that copy leaves the asset unchanged.

## See also

[Prefabs](../Editor/Prefabs.md) · [GameObject.Instantiate](GameObject.md#instantiate) · [Behaviour](Behaviour.md)
