# Vector3

**Namespace**  `Lightsteam`
**Inherits**  System.ValueType

Three single-precision coordinates used for positions, directions and scale. Right is +X, up is +Y and forward is +Z. Normalize before multiplying a direction by speed.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
Vector3 direction = (Vector3.Forward + Vector3.Right).Normalized();
transform.Translate(direction * 3f * WorldTime.DeltaTime);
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

## Length

`float Length()`

Returns the Euclidean magnitude.

## LengthSquared

`float LengthSquared()`

Returns the squared magnitude. It is faster than `Length` for comparing distances. Compare it with a squared distance.

## Normalized

`Vector3 Normalized()`

Returns a unit direction. Zero-length input returns Zero.

## Dot

`static float Dot(Vector3 a, Vector3 b)`

Returns the scalar dot product. Perpendicular unit directions give zero.

## Cross

`static Vector3 Cross(Vector3 a, Vector3 b)`

Returns the perpendicular vector using the ordered pair a and b. Reversing the inputs reverses the result.

## Distance

`static float Distance(Vector3 a, Vector3 b)`

Returns the straight-line distance between two points.

## Lerp

`static Vector3 Lerp(Vector3 a, Vector3 b, float t)`

Linearly blends from `a` to `b`. Values of `t` outside zero through one extrapolate.

## MoveTowards

`static Vector3 MoveTowards(Vector3 current, Vector3 target, float maxDistanceDelta)`

Moves from `current` toward `target` by at most `maxDistanceDelta` metres, stopping at the target. Negative distances move away.

## Reflect

`static Vector3 Reflect(Vector3 direction, Vector3 normal)`

Reflects the input direction across a plane with the supplied normal, preserving length. A zero normal leaves the direction unchanged.

## Angle

`static float Angle(Vector3 from, Vector3 to)`

Returns the smaller angle between the vectors in degrees, from zero to 180. Returns zero if either vector has zero length.

## SignedAngle

`static float SignedAngle(Vector3 from, Vector3 to, Vector3 axis)`

Returns the angle between the vectors in degrees, from -180 to 180. The sign is that of the turn around `axis`, in the direction that [Quaternion.AngleAxis](Quaternion.md#angleaxis) turns. Returns zero if either vector has zero length.

## Project

`static Vector3 Project(Vector3 vector, Vector3 onNormal)`

Returns the part of the vector along `onNormal`, which can have any length. A zero normal returns zero.

## ProjectOnPlane

`static Vector3 ProjectOnPlane(Vector3 vector, Vector3 planeNormal)`

Removes the part of the vector along the normal. Use it to slide a movement along a surface. A zero normal leaves the vector unchanged.

## ClampMagnitude

`static Vector3 ClampMagnitude(Vector3 vector, float maxLength)`

Shortens the vector to `maxLength` if it is longer. The direction stays the same.

## SmoothDamp

`static Vector3 SmoothDamp(Vector3 current, Vector3 target, ref Vector3 currentVelocity, float smoothTime, float maxSpeed = Mathf.Infinity, float? deltaTime = null)`

Moves toward a target like a damped spring and does not overshoot it. Keep `currentVelocity` in a field that starts at zero and pass the same one every frame. From rest, the value covers about 60% of the way in `smoothTime` seconds and 98% in three times as long. `maxSpeed` limits the speed in units per second. `deltaTime` defaults to [WorldTime.DeltaTime](WorldTime.md#deltatime). A step of zero, such as in a paused game, returns `current`.

## Slerp

`static Vector3 Slerp(Vector3 a, Vector3 b, float t)`

Turns from the direction of `a` to that of `b` at a constant speed while blending the lengths. Opposite directions turn around an arbitrary perpendicular axis. If either vector is zero, this is the same as `Lerp`. Values of `t` outside zero through one extrapolate.

## RotateTowards

`static Vector3 RotateTowards(Vector3 current, Vector3 target, float maxDegreesDelta, float maxLengthDelta)`

Turns `current` toward the direction of `target` by at most `maxDegreesDelta` and changes its length by at most `maxLengthDelta`. A negative angle does not turn it. If either vector is zero, only the length limit applies.

## Min

`static Vector3 Min(Vector3 a, Vector3 b)`

Returns the smaller value of each component.

## Max

`static Vector3 Max(Vector3 a, Vector3 b)`

Returns the larger value of each component.

## Scale

`static Vector3 Scale(Vector3 a, Vector3 b)`

Multiplies the vectors component by component.

## Operators

`static implicit operator Vector3(Vector2 v)`

`static explicit operator Vector3(Vector4 v)`

`static Vector3 operator +(Vector3 a, Vector3 b)`

`static Vector3 operator -(Vector3 a, Vector3 b)`

`static Vector3 operator -(Vector3 a)`

`static Vector3 operator *(Vector3 a, float b)`

`static Vector3 operator *(float b, Vector3 a)`

`static Vector3 operator /(Vector3 a, float b)`

`static bool operator !=(Vector3 left, Vector3 right)`

`static bool operator ==(Vector3 left, Vector3 right)`

A Vector2 converts without a cast and gets a Z of zero. A cast from Vector4 drops W. Add or subtract corresponding coordinates, negate a vector, or multiply or divide all coordinates by a scalar. Equality compares stored components.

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

## See also

[Vector3Int](Vector3Int.md) · [Quaternion](Quaternion.md) · [Plane](Plane.md) · [Transform](Transform.md) · [C# behaviours](../Scripting/Behaviours.md)
