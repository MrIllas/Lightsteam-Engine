# Vector4

**Namespace**  `Lightsteam`
**Inherits**  System.ValueType

Four single-precision components. Use this type for a four-channel shader vector. Construct a new value when changing channels.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
var parameters = new Vector4(1, 0.5f, 0, 1);
Shader.SetGlobalVector("windParameters", parameters);
```

## Constructor

`Vector4(float X, float Y, float Z, float W)`

`Vector4(Vector3 xyz, float w)`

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

## Zero

`static Vector4 Zero { get; }`

Vector (0, 0, 0, 0).

## One

`static Vector4 One { get; }`

Vector (1, 1, 1, 1).

## Length

`float Length()`

Returns the Euclidean magnitude over all four components.

## Dot

`static float Dot(Vector4 a, Vector4 b)`

Returns the dot product.

## Lerp

`static Vector4 Lerp(Vector4 a, Vector4 b, float t)`

Linearly blends from `a` to `b`. Values of `t` outside zero through one extrapolate.

## Operators

`static explicit operator Vector4(Vector2 v)`

`static explicit operator Vector4(Vector3 v)`

`static Vector4 operator +(Vector4 a, Vector4 b)`

`static Vector4 operator -(Vector4 a, Vector4 b)`

`static Vector4 operator -(Vector4 a)`

`static Vector4 operator *(Vector4 a, float b)`

`static Vector4 operator *(float b, Vector4 a)`

`static Vector4 operator /(Vector4 a, float b)`

`static bool operator !=(Vector4 left, Vector4 right)`

`static bool operator ==(Vector4 left, Vector4 right)`

Add or subtract corresponding components, negate a vector, or multiply or divide all components by a scalar. A cast from a smaller vector fills the missing components with zero. [Color](Color.md) converts without a cast. Equality compares stored components.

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

## See also

[Color](Color.md) · [C# behaviours](../Scripting/Behaviours.md)
