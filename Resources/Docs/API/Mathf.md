# Mathf

**Namespace**  `Lightsteam`
**Inherits**  System.Object

Number helpers for gameplay: trigonometry, rounding, blending, angles and noise. Trigonometry uses radians. The helpers with Angle in their name use degrees. Clamp a blend factor first if extrapolation would be invalid.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
float t = Mathf.Clamp((float)WorldTime.Elapsed / 2f, 0, 1);
float height = Mathf.Lerp(1, 5, t);
float sway = Mathf.Sin((float)WorldTime.Elapsed * 90 * Mathf.Deg2Rad);
```

## Infinity

`const float Infinity = float.PositiveInfinity`

An unbounded distance for ray queries. Use finite values for scene positions and transforms.

## Clamp

`static float Clamp(float x, float min, float max)`

Returns x constrained to the inclusive interval from min to max. A min above max throws `ArgumentException`.

## Lerp

`static float Lerp(float a, float b, float t)`

Returns a + (b - a) * t. Values outside zero through one extrapolate.

## Clamp01

`static float Clamp01(float value)`

Constrains `value` to the inclusive interval from zero to one.

## SmoothStep

`static float SmoothStep(float from, float to, float t)`

Clamps `t` to zero through one, then blends between the endpoints with smooth acceleration and deceleration.

## MoveTowards

`static float MoveTowards(float current, float target, float maxDelta)`

Moves the current value toward the target by up to `maxDelta`, stopping at the target. A negative step moves away.

## Repeat

`static float Repeat(float t, float length)`

Wraps `t` over a positive period, including for negative input. For example, `Repeat(-1, 4)` returns 3. A nonpositive period returns zero.

## PingPong

`static float PingPong(float t, float length)`

Returns a repeating ramp from zero to `length` and back. A complete cycle spans twice the supplied positive length.

## Approximately

`static bool Approximately(float a, float b)`

Tests equality with a relative tolerance of about one part per million. For a fixed distance tolerance, compare the absolute difference against that distance.

## PI

`const float PI`

Half a turn in radians.

## Deg2Rad

`const float Deg2Rad`

Multiply degrees by this to get radians.

## Rad2Deg

`const float Rad2Deg`

Multiply radians by this to get degrees.

## Sin

`static float Sin(float radians)`

Returns the sine of an angle.

## Cos

`static float Cos(float radians)`

Returns the cosine of an angle.

## Tan

`static float Tan(float radians)`

Returns the tangent of an angle.

## Asin

`static float Asin(float value)`

Returns the angle in radians with this sine, from -PI/2 to PI/2. Returns NaN outside -1 through 1.

## Acos

`static float Acos(float value)`

Returns the angle in radians with this cosine, from zero to PI. Returns NaN outside -1 through 1.

## Atan

`static float Atan(float value)`

Returns the angle in radians with this tangent, from -PI/2 to PI/2.

## Atan2

`static float Atan2(float y, float x)`

Returns the angle in radians from the +X axis to the point (x, y), from -PI to PI. Y comes first.

## Sqrt

`static float Sqrt(float value)`

Returns the square root. A negative value gives NaN.

## Pow

`static float Pow(float value, float power)`

Raises `value` to a power. A negative value with a fractional power gives NaN.

## Abs

`static float Abs(float value)`

`static int Abs(int value)`

Returns the value without its sign.

## Min

`static float Min(float a, float b)`

`static int Min(int a, int b)`

Returns the smaller value.

## Max

`static float Max(float a, float b)`

`static int Max(int a, int b)`

Returns the larger value.

## Sign

`static float Sign(float value)`

Returns 1 for a positive value, -1 for a negative value and 0 for zero.

## Floor

`static float Floor(float value)`

Rounds down to a whole number. `Floor(-1.5f)` returns -2.

## Ceil

`static float Ceil(float value)`

Rounds up to a whole number. `Ceil(-1.5f)` returns -1.

## Round

`static float Round(float value)`

Rounds to the nearest whole number. A value halfway between two goes to the even one, so 2.5 returns 2 and 3.5 returns 4.

## FloorToInt

`static int FloorToInt(float value)`

Same as `Floor`, but returns an int.

## CeilToInt

`static int CeilToInt(float value)`

Same as `Ceil`, but returns an int.

## RoundToInt

`static int RoundToInt(float value)`

Same as `Round`, but returns an int.

## InverseLerp

`static float InverseLerp(float a, float b, float value)`

Returns the `t` for which `Lerp(a, b, t)` gives `value`. A value outside the range returns less than zero or more than one. Use `Clamp01` to limit it. Equal endpoints return zero.

## SmoothDamp

`static float SmoothDamp(float current, float target, ref float currentVelocity, float smoothTime, float maxSpeed = Infinity, float? deltaTime = null)`

Moves toward a target like a damped spring and does not overshoot it. Keep `currentVelocity` in a field that starts at zero and pass the same one every frame. From rest, the value covers about 60% of the way in `smoothTime` seconds and 98% in three times as long. `maxSpeed` limits the speed in units per second. `deltaTime` defaults to [WorldTime.DeltaTime](WorldTime.md#deltatime). A step of zero, such as in a paused game, returns `current`.

## DeltaAngle

`static float DeltaAngle(float current, float target)`

Returns the shortest signed turn in degrees between two angles, above -180 and up to 180. `DeltaAngle(350, 10)` returns 20.

## LerpAngle

`static float LerpAngle(float a, float b, float t)`

Blends two angles in degrees along the shortest turn. The result can pass 360. `t` outside zero through one extrapolates.

## MoveTowardsAngle

`static float MoveTowardsAngle(float current, float target, float maxDelta)`

Turns an angle in degrees toward the target along the shortest way, by up to `maxDelta`. On the way the result can pass 360 or drop below zero. On arrival it is exactly `target`.

## PerlinNoise

`static float PerlinNoise(float x, float y)`

Returns smooth noise from zero to one. Most values are near the middle. The same coordinates always give the same value. Every point with whole coordinates returns 0.5, so step by a fraction.

## See also

[AnimationCurve](AnimationCurve.md) · [Random](Random.md) · [WorldTime](WorldTime.md) · [C# behaviours](../Scripting/Behaviours.md)
