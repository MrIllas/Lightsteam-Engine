# Light

**Namespace**  `Lightsteam`
**Inherits**  [Component](Component.md)

Illuminates surfaces that use Lightsteam/Lit or custom lighting functions. A view uses up to 32 lights, directional lights first, followed by the nearest local lights. For ambient lighting use [RenderSettings](RenderSettings.md).

## Example

Inside a behaviour callback on a spatial object without a light.

```csharp
var lamp = gameObject.AddComponent<Light>();
lamp.Type = LightType.Spot;
lamp.Color = new Color(1f, 0.8f, 0.6f);
lamp.Intensity = 4f;
lamp.Range = 12f;
lamp.SpotAngle = 45f;
lamp.InnerSpotAngle = 25f;
```

## Type

`LightType Type { get; set; }` selects Directional, Point or Spot. Directional and spot lights shine along the transform's forward axis. Point lights radiate from the object's position.

## Color

`Color Color { get; set; }` sets RGB. Use 0 to 1 for ordinary colors. The API accepts channel values up to 1,000. Lighting calculations use linear RGB. Alpha is ignored.

## Intensity

`float Intensity { get; set; }` controls brightness from 0 to 1,000,000. Point and spot lights use inverse-square falloff.

## Range

`float Range { get; set; }` sets the cutoff distance for point and spot lights, from 0.001 to 1,000,000 world units.

## SpotAngle

`float SpotAngle { get; set; }` specifies the full outer cone angle in degrees, from 1 to 179.

## InnerSpotAngle

`float InnerSpotAngle { get; set; }` specifies the full-brightness cone in degrees, from 0 to 179, capped at SpotAngle.
