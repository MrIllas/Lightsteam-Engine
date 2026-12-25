# TooltipAttribute

**Namespace**  `Lightsteam`
**Inherits**  System.Attribute

Provides help text for a field in the Inspector. Include units or constraints that are hard to convey in the field name. The tooltip does not enforce a range.

## Example

Inside a class derived from `Behaviour` with `using Lightsteam;` in the file.

```csharp
[Tooltip("Metres per second")] public float speed = 5f;
```

## Constructor

`TooltipAttribute(string text)`

Apply it to a field of a [Behaviour](Behaviour.md). The text appears when the pointer rests on the field.

## Text

`string Text { get; }`

Returns the text supplied to the attribute constructor.

## See also

[RangeAttribute](RangeAttribute.md) · [Inspector fields](../Editor/Inspector.md#inspector-and-saved-data)
