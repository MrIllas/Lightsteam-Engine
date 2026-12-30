# Quaternion

**Namespace**  `Lightsteam`
**Inherits**  System.ValueType

An XYZW rotation. Use a unit quaternion for orientation. The all-zero default differs from the identity rotation. Multiplication composes rotations and order matters.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
transform.LocalRotation = Quaternion.AngleAxis(45, Vector3.Up);
```

## Constructor

`Quaternion(float X, float Y, float Z, float W)`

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

## Identity

`static Quaternion Identity { get; }`

Leaves points and orientations unchanged.

## AngleAxis

`static Quaternion AngleAxis(float degrees, Vector3 axis)`

Returns a rotation by degrees around the normalized axis. A zero axis returns the identity rotation.

## Euler

`static Quaternion Euler(float x, float y, float z)`

`static Quaternion Euler(Vector3 degrees)`

Applies Z, then X, then Y in degrees. This matches [Transform.EulerAngles](Transform.md#eulerangles). From identity, positive X tilts the camera down and positive Y turns it right. For example, `Euler(45, 0, 0)` aims an unparented camera at the origin from (0, 5, −5).

## Inverse

`static Quaternion Inverse(Quaternion q)`

Returns the inverse of a nonzero rotation. Multiply by it to undo the rotation.

## LookRotation

`static Quaternion LookRotation(Vector3 forward)`

`static Quaternion LookRotation(Vector3 forward, Vector3 upwards)`

Aligns local +Z with `forward`. The optional up hint defaults to world up. A parallel hint uses a fallback axis. A zero forward vector yields identity.

## Lerp

`static Quaternion Lerp(Quaternion a, Quaternion b, float t)`

Blends the orientations linearly and normalizes the result. Use `t` from zero through one to interpolate between them.

## Slerp

`static Quaternion Slerp(Quaternion a, Quaternion b, float t)`

Interpolates orientations at constant angular speed for a linearly changing `t` from zero to one.

## Normalized

`Quaternion Normalized()`

Returns the rotation with unit length. A zero quaternion returns the identity rotation.

## Dot

`static float Dot(Quaternion a, Quaternion b)`

Returns the dot product. For unit quaternions, 1 and -1 both mean the same orientation.

## Angle

`static float Angle(Quaternion a, Quaternion b)`

Returns the smallest turn between two orientations in degrees, from zero to 180.

## RotateTowards

`static Quaternion RotateTowards(Quaternion from, Quaternion to, float maxDegreesDelta)`

Turns `from` toward `to` by at most `maxDegreesDelta`, stopping at the target. A negative step does not turn it.

## FromToRotation

`static Quaternion FromToRotation(Vector3 from, Vector3 to)`

Returns the shortest rotation that turns one direction into another. Opposite directions use an arbitrary perpendicular axis. A zero direction returns the identity rotation.

## ToEulerAngles

`Vector3 ToEulerAngles()`

Returns degrees for `Euler`. Pitch X ranges from −90 to 90. At either end Z is zero and Y includes the roll. Different angles can describe the same rotation. For world angles use `transform.Rotation.ToEulerAngles()`.

## ToAngleAxis

`void ToAngleAxis(out float degrees, out Vector3 axis)`

Returns the rotation as a turn from zero to 180 degrees around a unit axis. Without rotation the axis is `Vector3.Right`.

## Operators

`static Quaternion operator *(Quaternion a, Quaternion b)`

`static Vector3 operator *(Quaternion q, Vector3 v)`

`static bool operator !=(Quaternion left, Quaternion right)`

`static bool operator ==(Quaternion left, Quaternion right)`

Multiply two rotations to compose them, with the right-hand rotation applied first. Multiplying a rotation by a vector rotates that vector. Equality compares components.

## ToString

`string ToString()`

Returns a readable representation of the current value.

## GetHashCode

`int GetHashCode()`

Returns a hash for use in collections. It is unsuitable as a persistent asset ID.

## Equals

`bool Equals(object obj)`

`bool Equals(Quaternion other)`

Tests value equality across the stored components.

## Deconstruct

`void Deconstruct(out float X, out float Y, out float Z, out float W)`

Copies the stored components into the corresponding output parameters.

## See also

[Vector3](Vector3.md) · [Matrix4x4](Matrix4x4.md) · [Transform](Transform.md) · [C# behaviours](../Scripting/Behaviours.md)
