# HideInInspectorAttribute

**Namespace**  `Lightsteam`
**Inherits**  System.Attribute

Hides an otherwise serialized field in the Inspector while retaining its saved value. Use it for state that designers should not edit directly.

## Example

Inside a class derived from `Behaviour` with `using Lightsteam;` in the file.

```csharp
[HideInInspector] public int stage = 1;
```

## Constructor

`HideInInspectorAttribute()`

Apply it to a field of a [Behaviour](Behaviour.md).

## See also

[SerializeFieldAttribute](SerializeFieldAttribute.md) · [Inspector fields](../Editor/Inspector.md#inspector-and-saved-data)
