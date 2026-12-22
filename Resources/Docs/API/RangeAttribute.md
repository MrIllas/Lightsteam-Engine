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

`RangeAttribute(Double min, Double max)`

Applies RangeAttribute to the declaration. Displays a numeric Inspector slider between the supplied bounds.

## Min

`Double Min { get; }`

Lower Inspector slider limit.

## Max

`Double Max { get; }`

Upper Inspector slider limit.

## See also

[SerializeFieldAttribute](SerializeFieldAttribute.md) · [Inspector fields](../Editor/Inspector.md#inspector-and-saved-data)
