# HeaderAttribute

**Namespace**  `Lightsteam`
**Inherits**  System.Attribute

Starts a labelled section above a serialized field in the Inspector. Use a short label to group related fields. It has no effect on a hidden field.

## Example

Inside a class derived from `Behaviour` with `using Lightsteam;` in the file.

```csharp
[Header("Movement")] public float speed = 5f;
```

## Constructor

`HeaderAttribute(string text)`

Apply it to a field of a [Behaviour](Behaviour.md). The text is the title of the section.

## Text

`string Text { get; }`

Returns the text supplied to the attribute constructor.

## See also

[TooltipAttribute](TooltipAttribute.md) · [Inspector fields](../Editor/Inspector.md#inspector-and-saved-data)
