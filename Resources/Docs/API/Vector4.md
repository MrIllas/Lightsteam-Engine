# Vector4

**Namespace**  `Lightsteam`
**Inherits**  System.ValueType

Four single-precision components. Use this type for a four-channel shader vector. Construct a new value when changing channels.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
var parameters = new Vector4(1, 0.5f, 0, 1);
gameObject.GetComponent<Material>()?.SetVector("tint", parameters);
```

## Constructor

`Vector4(float X, float Y, float Z, float W)`

Creates the value from the components in the order shown.

## X

`float X { get; init; }`

X component.

## Y

`float Y { get; init; }`

Y component.

## Z

`float Z { get; init; }`

Z component.

## W

`float W { get; init; }`

W component.

## ToString

`string ToString()`

Returns a readable representation of the current value.

## GetHashCode

`int GetHashCode()`

Returns a hash for use in collections. It is unsuitable as a persistent asset ID.

## Equals

`bool Equals(object obj)`

`bool Equals(Vector4 other)`

Tests value equality across the stored components.

## Deconstruct

`void Deconstruct(out float X, out float Y, out float Z, out float W)`

Copies the stored components into the corresponding output parameters.

## Operators

`static bool operator !=(Vector4 left, Vector4 right)`

`static bool operator ==(Vector4 left, Vector4 right)`

Equality compares stored components.

## See also

[Color](Color.md) · [C# behaviours](../Scripting/Behaviours.md)
