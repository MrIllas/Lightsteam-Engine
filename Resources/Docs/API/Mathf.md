# Mathf

**Namespace**  `Lightsteam`
**Inherits**  System.Object

Floating-point helpers for limiting a value or blending between two values. Clamp the blend factor first if extrapolation would be invalid.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
float t = Mathf.Clamp(Time.Elapsed / 2f, 0, 1);
float height = Mathf.Lerp(1, 5, t);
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

## See also

[Time](Time.md) · [C# behaviours](../Scripting/Behaviours.md)
