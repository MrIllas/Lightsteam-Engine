# DisallowMultipleComponentAttribute

**Namespace**  `Lightsteam`
**Inherits**  System.Attribute

Restricts a behaviour and its derived classes to a single instance per GameObject. Without this attribute, the same behaviour can be attached several times.

## Example

```csharp
using Lightsteam;

[DisallowMultipleComponent]
public sealed class PlayerController : Behaviour {}
```

## Constructor

`DisallowMultipleComponentAttribute()`

Apply to a [Behaviour](Behaviour.md) class. An attempt to add a duplicate with [AddComponent](GameObject.md#addcomponent) throws InvalidOperationException.

## See also

[RequireComponentAttribute](RequireComponentAttribute.md) · [Behaviour](Behaviour.md)
