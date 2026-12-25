# RequireComponentAttribute

**Namespace**  `Lightsteam`
**Inherits**  System.Attribute

Declares a component dependency. Add one attribute for each required type. The editor and [GameObject.AddComponent](GameObject.md#addcomponent) add missing dependencies on attachment. After changing requirements, check existing instances before Play.

## Example

```csharp
using Lightsteam;

[RequireComponent(typeof(MeshRenderer))]
public sealed class VisibleTarget : Behaviour {}
```

## Constructor

`RequireComponentAttribute(System.Type type)`

Use a concrete component type. Circular dependencies are rejected.

## Type

`System.Type Type { get; }`

The required component type.

## See also

[DisallowMultipleComponentAttribute](DisallowMultipleComponentAttribute.md) · [AddComponent](GameObject.md#addcomponent)
