# WorldTime

**Namespace**  `Lightsteam`
**Inherits**  System.Object

Use this clock for movement, gameplay timers and physics. The world starts at 1x and keeps its time, speed and pause state across scene changes. Stop resets the session.

## Example

Press P to pause or resume the simulation. Press 3 to run at triple speed. The input callback keeps running while the world is paused.

```csharp
using Lightsteam;

public sealed class Simulation : Behaviour
{
	public override void Update()
	{
		if (Input.GetKeyDown(Key.P))
		{
			if (WorldTime.IsPaused) WorldTime.Resume();
			else WorldTime.Pause();
		}
		if (Input.GetKeyDown(Key.D3)) WorldTime.Scale = 3f;
	}

	public override void WorldUpdate()
	{
		transform.Translate(Vector3.Right * 2f * WorldTime.DeltaTime);
	}
}
```

## Scale

`static float Scale { get; set; }`

The requested speed for this frame. Finite values are clamped to 0 through 10. Zero pauses the world. Positive values set its speed and resume it. A change takes effect next frame, so all callbacks in the current frame see the same scale.

## Pause

`static void Pause()`

Sets the next scale to zero and remembers the last positive speed. Physics, delayed destruction, shader time, [WorldUpdate](Behaviour.md#worldupdate) and [WorldLateUpdate](Behaviour.md#worldlateupdate) stop. Update and LateUpdate still run and can change objects directly.

## Resume

`static void Resume()`

Restores the last positive speed on the next frame. Call it from Update or a game control that runs while the world is paused.

## IsPaused

`static bool IsPaused { get; }`

True when Scale is zero. Editor Pause independently stops both clocks. A manual Tick advances both clocks by 1/60 second and runs all callbacks for that step regardless of scale. It preserves both pause states.

## Elapsed

`static double Elapsed { get; }`

Accepted simulation seconds. During FixedUpdate and collision callbacks this is the current fixed step's time. Frame callbacks see the full simulation interval including the remaining fraction of a step.

## DeltaTime

`static float DeltaTime { get; }`

World seconds advanced this frame. It equals FixedDeltaTime during physics callbacks and zero on ordinary paused frames. Use [GameTime.DeltaTime](GameTime.md#deltatime) for unscaled movement.

## FixedDeltaTime

`const float FixedDeltaTime = 1f / 60`

Duration of one physics step in world seconds. A game frame runs zero to eight steps.

## FrameCount

`static int FrameCount { get; }`

Number of frames that advanced the world, including manual ticks. An advancing frame may be shorter than a physics step.

## FixedStepCount

`static long FixedStepCount { get; }`

Number of simulation steps since Play, including the current step in FixedUpdate.

## DroppedTime

`static double DroppedTime { get; }`

Total discarded world seconds. Each frame takes up to 0.1 game seconds, multiplies by Scale and accepts up to eight fixed steps of new time. Physics retains any previously credited partial step. The engine discards excess time permanently so timers stay synchronized with physics. Time spent paused does not count as discarded time.

At 30 FPS and 10x, each frame requests about 333 ms. The world and physics advance about 133 ms and DroppedTime grows by about 200 ms. Check the actual speed in [Project Settings > Time](../Editor/Project-Settings.md#time).

## See also

[GameTime](GameTime.md) · [C# behaviours](../Scripting/Behaviours.md)
