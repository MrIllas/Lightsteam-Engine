# Light

**Namespace**  `Lightsteam`
**Inherits**  [Component](Component.md)

Directional and spot lights shine along the forward axis of the transform. Materials that use the [lighting context](../Assets/Shaders.md) evaluate lights in the surface's part of the view. The older lighting helpers still use up to 32 lights, with directional lights first and local lights ordered by distance to the camera. A value outside the limits below throws `InvalidOperationException`.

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
lamp.Shadows = true;
lamp.ShadowResolution = 512;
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

## Shadows

Enable `Shadows` on a light. On each [MeshRenderer](MeshRenderer.md), `CastShadows` and `ReceiveShadows` control the two sides of the interaction. Both default to true. A cutout surface uses the same discard test as its visible pass. Transparent materials do not cast shadows.

| Property | Default | Meaning |
| --- | --- | --- |
| `Shadows` | false | Request space in the current camera's shadow atlas. |
| `ShadowResolution` | 512 | Width of one tile in texels. Choose 128, 256, 512 or 1024. |
| `ShadowStrength` | 1 | Fraction of blocked direct light removed, from 0 to 1. |
| `ShadowDistance` | 80 | Maximum camera depth for shadow receivers, in world units. |
| `ShadowMask` | −1 | Layer bits for casters. −1 includes all layers. |
| `ShadowBias` | 0.001 | Depth offset from 0 to 0.1. Reduce it if shadows detach. |
| `ShadowNormalBias` | 0.01 | Receiver offset along its normal, from 0 to 1 world unit. |
| `ShadowFilter` | true | Average nine depth comparisons. Disable for hard edges. |

Each view has up to 16 tiles. A spot light uses one, a directional light uses three cascades and a point light uses six faces. When a light cannot fit it continues to illuminate surfaces without shadowing them. Lower resolution reduces memory use and keeps the same tile count.

## See also

[LightType](LightType.md) · [RenderSettings](RenderSettings.md) · [Shaders](../Assets/Shaders.md)
