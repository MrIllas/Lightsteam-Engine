# Time

**Namespace**  `Lightsteam`
**Inherits**  System.Object

Scaled game time in seconds. Use DeltaTime for frame-rate independent movement. A paused Tick advances one fixed step. Stopping resets the time scale.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
float distance = 4f * Time.DeltaTime;
transform.Translate(Vector3.Right * distance);
```

## DeltaTime

`static float DeltaTime { get; }`

Simulation interval for this frame in seconds. Inside [FixedUpdate](Behaviour.md#fixedupdate) it equals `FixedDeltaTime`.

## Elapsed

`static float Elapsed { get; }`

Elapsed simulation time in seconds.

## Scale

`static float Scale { get; set; }`

Simulation speed multiplier, constrained to 0 through 10. One is normal speed. Use a value such as 0.3 for slow motion.

## FixedDeltaTime

`const float FixedDeltaTime = 1f / 60`

Fixed simulation interval of 1/60 second.

## FrameCount

`static int FrameCount { get; }`

Number of simulation frames since Play began, including manual ticks. Stop resets the count.

## IsPaused

`static bool IsPaused { get; }`

True during editor Pause, including a manual Tick. Setting `Scale` to zero leaves the pause state unchanged.

## See also

[Behaviour](Behaviour.md) · [C# behaviours](../Scripting/Behaviours.md)
