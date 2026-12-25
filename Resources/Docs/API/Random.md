# Random

**Namespace**  `Lightsteam`
**Inherits**  System.Object

Generate random samples for gameplay. Every Play starts with a new seed. Call `InitState` for a repeatable sequence. Qualify `Lightsteam.Random` if your script also imports `System.Random`.

## Example

Inside `Start` with `using Lightsteam;` in the file.

```csharp
transform.Position += Lightsteam.Random.InsideUnitSphere * 5;
```

## Value

`static float Value { get; }`

Returns a uniform sample from zero inclusive to one exclusive.

## OnUnitSphere

`static Vector3 OnUnitSphere { get; }`

Returns a direction sampled uniformly on the unit sphere.

## InsideUnitSphere

`static Vector3 InsideUnitSphere { get; }`

Returns a position sampled uniformly by volume within a sphere of radius one centered at the origin.

## Range

`static int Range(int min, int max)`

`static float Range(float min, float max)`

The integer overload includes `min` and excludes `max`. Equal bounds return `min`. A `min` above `max` throws `ArgumentOutOfRangeException`. The float overload linearly interpolates from `min` to `max` using `Value`.

## InsideUnitCircle

`static Vector2 InsideUnitCircle { get; }`

Returns a position sampled uniformly by area within a circle of radius one centered at the origin.

## Rotation

`static Quaternion Rotation { get; }`

Returns a rotation sampled uniformly over all orientations.

## InitState

`static void InitState(int seed)`

Restarts the sequence. The same seed always gives the same samples.

## State

`static ulong State { get; set; }`

The position in the sequence. Store it, for example in a saved game, and assign it later to continue from the same point.

## See also

[Vector3](Vector3.md) · [Mathf](Mathf.md)
