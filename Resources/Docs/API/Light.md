# Light

**Namespace**  `Lightsteam`
**Inherits**  [Component](Component.md)

Lights surfaces that use Lightsteam/Lit or the lighting functions of [Lightsteam.hlsl](../Assets/Shaders.md#lightsteamhlsl). Directional and spot lights shine along the forward axis of the transform. A view uses up to 32 lights: directional lights first, then the nearest. Lights do not cast shadows. A value outside the limits below throws `InvalidOperationException`.

## Example

Inside a behaviour callback on an object without a light.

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

`LightType Type { get; set; }`

Directional, Point or Spot. See [LightType](LightType.md). Defaults to Directional.

## Color

`Color Color { get; set; }`

An sRGB color. Use channels from 0 to 1 for ordinary colors. Values from 0 to 1,000 are accepted. Alpha is ignored. Defaults to white.

## Intensity

`float Intensity { get; set; }`

Brightness from 0 to 1,000,000. Point and spot lights reach this value at one metre and fall off with the square of the distance. Defaults to 1.

## Range

`float Range { get; set; }`

Distance in metres where a point or spot light ends, from 0.001 to 1,000,000. Defaults to 10.

## SpotAngle

`float SpotAngle { get; set; }`

Full angle of the cone in degrees, from 1 to 179. Defaults to 45. Setting it below `InnerSpotAngle` lowers that value too.

## InnerSpotAngle

`float InnerSpotAngle { get; set; }`

The part of the cone with full brightness, in degrees. From 0 to 179. A value above SpotAngle is reduced to SpotAngle. Defaults to 30.

## See also

[LightType](LightType.md) · [RenderSettings](RenderSettings.md) · [Shaders](../Assets/Shaders.md)
