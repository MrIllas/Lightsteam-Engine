# Vector3

**Namespace**  `Lightsteam`
**Inherits**  System.ValueType

Three single-precision coordinates used for positions, directions and scale. Right is +X, up is +Y and forward is +Z. Normalize before multiplying a direction by speed.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
Vector3 direction = (Vector3.Forward + Vector3.Right).Normalized();
transform.Translate(direction * 3f * Time.DeltaTime);
```

## Constructor

`Vector3(float X, float Y, float Z)`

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

## Forward

`static Vector3 Forward { get; }`

Unit vector (0, 0, 1).

## Up

`static Vector3 Up { get; }`

Unit vector (0, 1, 0).

## Right

`static Vector3 Right { get; }`

Unit vector (1, 0, 0).

## Zero

`static Vector3 Zero { get; }`

Vector (0, 0, 0).

## Length

`float Length()`

Returns the Euclidean magnitude.

## Normalized

`Vector3 Normalized()`

Returns a unit direction. Zero-length input returns Zero.

## Dot

`static float Dot(Vector3 a, Vector3 b)`

Returns the scalar dot product. Perpendicular unit directions give zero.

## Cross

`static Vector3 Cross(Vector3 a, Vector3 b)`

Returns the perpendicular vector using the ordered pair a and b. Reversing the inputs reverses the result.

## ToString

`string ToString()`

Returns a readable representation of the current value.

## GetHashCode

`int GetHashCode()`

Returns a hash for use in collections. It is unsuitable as a persistent asset ID.

## Equals

`bool Equals(object obj)`

`bool Equals(Vector3 other)`

Tests value equality across the stored components.

## Deconstruct

`void Deconstruct(out float X, out float Y, out float Z)`

Copies the stored components into the corresponding output parameters.

## Operators

`static Vector3 operator +(Vector3 a, Vector3 b)`

`static Vector3 operator -(Vector3 a, Vector3 b)`

`static Vector3 operator -(Vector3 a)`

`static Vector3 operator *(Vector3 a, float b)`

`static Vector3 operator *(float b, Vector3 a)`

`static Vector3 operator /(Vector3 a, float b)`

`static bool operator !=(Vector3 left, Vector3 right)`

`static bool operator ==(Vector3 left, Vector3 right)`

Add or subtract corresponding coordinates, negate a vector, or multiply or divide all coordinates by a scalar. Equality compares stored components.

## One

`static Vector3 One { get; }`

Vector (1, 1, 1). Use for unit scale.

## Down

`static Vector3 Down { get; }`

Unit vector (0, -1, 0).

## Left

`static Vector3 Left { get; }`

Unit vector (-1, 0, 0).

## Back

`static Vector3 Back { get; }`

Unit vector (0, 0, -1).

## Distance

`static float Distance(Vector3 a, Vector3 b)`

Returns the straight-line distance between two points.

## Lerp

`static Vector3 Lerp(Vector3 a, Vector3 b, float t)`

Linearly blends from `a` to `b`. Values of `t` outside zero through one extrapolate.

## MoveTowards

`static Vector3 MoveTowards(Vector3 current, Vector3 target, float maxDistanceDelta)`

Moves from `current` toward `target` by at most `maxDistanceDelta` scene units, stopping at the target. Negative distances move away.

## Reflect

`static Vector3 Reflect(Vector3 direction, Vector3 normal)`

Reflects the input direction across a plane with the supplied normal, preserving length. A zero normal leaves the direction unchanged.

## Angle

`static float Angle(Vector3 from, Vector3 to)`

Returns the smaller angle between the vectors in degrees, from zero to 180. Returns zero if either vector has zero length.

## See also

[Transform](Transform.md) · [C# behaviours](../Scripting/Behaviours.md)
