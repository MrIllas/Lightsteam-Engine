# GameTime

**Namespace**  `Lightsteam`
**Inherits**  System.Object

Use this clock for menus, input and camera controls that stay responsive when the simulation is paused or accelerated. Game time starts with Play or the exported game and continues across scene changes. Stop resets the session.

## Example

Inside a behaviour class with `using Lightsteam;` in the file.

```csharp
public override void Update()
{
	if (Input.GetKey(Key.W))
		transform.Translate(Vector3.Forward * 5f * GameTime.DeltaTime);
}
```

## Elapsed

`static double Elapsed { get; }`

Unscaled seconds since the session began. A long frame counts in full. Editor pause and Play compilation are outside the running session.

## DeltaTime

`static float DeltaTime { get; }`

Unscaled seconds for this game frame. All callbacks see the same game interval. For physics, use [WorldTime.FixedDeltaTime](WorldTime.md#fixeddeltatime).

## FrameCount

`static int FrameCount { get; }`

Counts game frames, including manual ticks and frames while the world is paused.

## IsPaused

`static bool IsPaused { get; }`

True during editor Pause, including Tick. Use [WorldTime.IsPaused](WorldTime.md#ispaused) to check the simulation separately.

## See also

[WorldTime](WorldTime.md) · [Behaviour](Behaviour.md)
