# Vector2

**Namespace**  `Lightsteam`
**Inherits**  System.ValueType

Two single-precision coordinates. `Input.MousePosition` uses Game pixels from the top left. Vector addition and subtraction operate component by component.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
Vector2 pixels = Input.MousePosition + new Vector2(8, 8);
```

## Constructor

`Vector2(float X, float Y)`

Creates the value from the components in the order shown.

## X

`float X { get; init; }`

X component.

## Y

`float Y { get; init; }`

Y component.

## ToString

`string ToString()`

Returns a readable representation of the current value.

## GetHashCode

`int GetHashCode()`

Returns a hash for use in collections. It is unsuitable as a persistent asset ID.

## Equals

`bool Equals(object obj)`

`bool Equals(Vector2 other)`

Tests value equality across the stored components.

## Deconstruct

`void Deconstruct(out float X, out float Y)`

Copies the stored components into the corresponding output parameters.

## Operators

`static Vector2 operator +(Vector2 a, Vector2 b)`

`static Vector2 operator -(Vector2 a, Vector2 b)`

`static Vector2 operator -(Vector2 a)`

`static Vector2 operator *(Vector2 a, float b)`

`static Vector2 operator *(float b, Vector2 a)`

`static Vector2 operator /(Vector2 a, float b)`

`static bool operator !=(Vector2 left, Vector2 right)`

`static bool operator ==(Vector2 left, Vector2 right)`

Add or subtract corresponding coordinates, negate a vector, or multiply or divide both coordinates by a scalar. Equality compares stored components.

## Zero

`static Vector2 Zero { get; }`

Vector (0, 0).

## One

`static Vector2 One { get; }`

Vector (1, 1).

## Length

`float Length()`

Returns the Euclidean magnitude.

## Normalized

`Vector2 Normalized()`

Returns a unit direction, or zero when the input has zero length.

## Distance

`static float Distance(Vector2 a, Vector2 b)`

Returns the straight-line distance between two points.

## Dot

`static float Dot(Vector2 a, Vector2 b)`

Returns the dot product. Perpendicular unit directions give zero.

## Lerp

`static Vector2 Lerp(Vector2 a, Vector2 b, float t)`

Linearly blends from `a` to `b`. Values of `t` outside zero through one extrapolate.

## See also

[Input](Input.md) · [C# behaviours](../Scripting/Behaviours.md)
