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

## Zero

`static Vector2 Zero { get; }`

Vector (0, 0).

## One

`static Vector2 One { get; }`

Vector (1, 1).

## Up

`static Vector2 Up { get; }`

Unit vector (0, 1). In Game pixels, +Y points down.

## Down

`static Vector2 Down { get; }`

Unit vector (0, -1).

## Left

`static Vector2 Left { get; }`

Unit vector (-1, 0).

## Right

`static Vector2 Right { get; }`

Unit vector (1, 0).

## Length

`float Length()`

Returns the Euclidean magnitude.

## LengthSquared

`float LengthSquared()`

Returns the squared magnitude. It is faster than `Length` for comparing distances. Compare it with a squared distance.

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

## MoveTowards

`static Vector2 MoveTowards(Vector2 current, Vector2 target, float maxDistanceDelta)`

Moves from `current` toward `target` by at most `maxDistanceDelta`, stopping at the target. Negative distances move away.

## SmoothDamp

`static Vector2 SmoothDamp(Vector2 current, Vector2 target, ref Vector2 currentVelocity, float smoothTime, float maxSpeed = Mathf.Infinity, float? deltaTime = null)`

Moves toward a target like a damped spring and does not overshoot it. Keep `currentVelocity` in a field that starts at zero and pass the same one every frame. From rest, the value covers about 60% of the way in `smoothTime` seconds and 98% in three times as long. `maxSpeed` limits the speed in units per second. `deltaTime` defaults to [WorldTime.DeltaTime](WorldTime.md#deltatime). A step of zero, such as in a paused game, returns `current`.

## ClampMagnitude

`static Vector2 ClampMagnitude(Vector2 vector, float maxLength)`

Shortens the vector to `maxLength` if it is longer. The direction stays the same.

## Reflect

`static Vector2 Reflect(Vector2 direction, Vector2 normal)`

Reflects the direction across a line with the supplied normal, preserving length.

## Perpendicular

`static Vector2 Perpendicular(Vector2 direction)`

Returns the vector turned 90 degrees from +X toward +Y, with the same length.

## Angle

`static float Angle(Vector2 from, Vector2 to)`

Returns the smaller angle between the vectors in degrees, from zero to 180. Returns zero if either vector has zero length.

## SignedAngle

`static float SignedAngle(Vector2 from, Vector2 to)`

Returns the angle in degrees from -180 to 180. Turning from +X toward +Y is positive. Returns zero if either vector has zero length.

## Operators

`static explicit operator Vector2(Vector3 v)`

`static explicit operator Vector2(Vector4 v)`

`static Vector2 operator +(Vector2 a, Vector2 b)`

`static Vector2 operator -(Vector2 a, Vector2 b)`

`static Vector2 operator -(Vector2 a)`

`static Vector2 operator *(Vector2 a, float b)`

`static Vector2 operator *(float b, Vector2 a)`

`static Vector2 operator /(Vector2 a, float b)`

`static bool operator !=(Vector2 left, Vector2 right)`

`static bool operator ==(Vector2 left, Vector2 right)`

A cast from a larger vector drops the extra components. Add or subtract corresponding coordinates, negate a vector, or multiply or divide both coordinates by a scalar. Equality compares stored components.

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

## See also

[Vector2Int](Vector2Int.md) · [Rect](Rect.md) · [Input](Input.md) · [C# behaviours](../Scripting/Behaviours.md)
