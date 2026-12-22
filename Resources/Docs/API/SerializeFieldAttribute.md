# SerializeFieldAttribute

**Namespace**  `Lightsteam`
**Inherits**  System.Attribute

Includes a private mutable instance field in saved data. Static, constant and readonly fields are excluded. Changing a field name can leave a saved override unmatched.

## Example

Inside a class derived from `Behaviour` with `using Lightsteam;` in the file.

```csharp
[SerializeField] private int lives = 3;
```

## Constructor

`SerializeFieldAttribute()`

Applies SerializeFieldAttribute to the declaration. Includes a private mutable instance field in saved data.

## See also

[HideInInspectorAttribute](HideInInspectorAttribute.md) · [Inspector fields](../Editor/Inspector.md#inspector-and-saved-data)
