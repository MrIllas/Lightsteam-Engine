# RangeAttribute

**Namespace**  `Lightsteam`
**Inherits**  System.Attribute

Displays a numeric Inspector slider between the supplied bounds. Use ordered limits. Validate assignments from code separately.

## Example

Inside a class derived from `Behaviour` with `using Lightsteam;` in the file.

```csharp
[Range(0, 20)] public float speed = 4f;
```

## Constructor

`RangeAttribute(double min, double max)`

Apply it to a numeric field of a [Behaviour](Behaviour.md). Both limits are inclusive.

## Min

`double Min { get; }`

Lower Inspector slider limit.

## Max

`double Max { get; }`

Upper Inspector slider limit.

## See also

[SerializeFieldAttribute](SerializeFieldAttribute.md) · [Inspector fields](../Editor/Inspector.md#inspector-and-saved-data)
