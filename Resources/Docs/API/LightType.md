# LightType

**Namespace**  `Lightsteam`
**Underlying type**  int

Selects the shape of a [Light](Light.md).

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
var sun = GameObject.Create("Sun");
sun.transform.EulerAngles = new Vector3(50, -30, 0);
sun.AddComponent<Light>().Type = LightType.Directional;
```

## Directional

`Directional = 0`

Parallel light along the forward axis of the transform, like the sun. Position and range have no effect. This is the default.

## Point

`Point = 1`

Light in every direction from the position of the object, up to [Range](Light.md#range).

## Spot

`Spot = 2`

A cone along the forward axis. [SpotAngle](Light.md#spotangle) and [InnerSpotAngle](Light.md#innerspotangle) set its shape.

## Area

`Area = 3`

A one-sided rectangular emitter. Set `Width` and `Height` in metres. The forward
axis determines the emitting side. Direct illumination uses the rectangle's
solid angle. Shadowing uses a cube captured from its center.

## See also

[Light](Light.md) · [RenderSettings](RenderSettings.md)
