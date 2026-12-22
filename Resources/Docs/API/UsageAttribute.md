# UsageAttribute

**Namespace**  `Lightsteam`
**Inherits**  System.Attribute

Supplies API usage metadata. Reflected types and members can expose this text in the Code Editor API view. It describes the contract and performs no validation.

## Example

Inside a class derived from `Behaviour` with `using Lightsteam;` in the file.

```csharp
[Usage("Duration in seconds")] public float duration = 1f;
```

## Constructor

`UsageAttribute(string text)`

Applies UsageAttribute to the declaration. Supplies API usage metadata.

## Text

`string Text { get; }`

Returns the text supplied to the attribute constructor.

## See also

[TooltipAttribute](TooltipAttribute.md) · [Inspector fields](../Editor/Inspector.md#inspector-and-saved-data)
