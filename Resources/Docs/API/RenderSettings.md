# RenderSettings

**Namespace**  `Lightsteam`
**Inherits**  System.Object

Lighting that belongs to the current scene. To change the saved value, open [View > Rendering > Lighting](../Editor/Lighting.md).

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
RenderSettings.AmbientLight = new Color(0.15f, 0.18f, 0.25f);
```

## AmbientLight

`static Color AmbientLight { get; set; }`

The scene's ambient color. Lit uses it directly. PBR uses it when the sky provides no diffuse lighting. Unlit ignores it. Custom shaders can read the linear value with `GetAmbientLight()`. Use channels from 0 to 1. Alpha is ignored. Stop restores the saved value. New scenes use (0.35, 0.37, 0.42).

## Scene environment

Check `RenderSettings.HasLighting` before using the following properties. They update
the linked environment for Play. Stop restores the saved asset.

| Property | Meaning |
| --- | --- |
| `Skybox` | Skybox resource. Assign null to use daylight. |
| `Daylight`, `FollowSun` | Daylight multiplier from 0 to 8 and whether its disk tracks the selected directional light. |
| `SkyRotation`, `SkyExposure`, `SkyTint` | Degrees, linear multiplier and sRGB color applied to the sky and its lighting. |
| `IrradianceIntensity`, `SpecularIntensity` | Separate diffuse and reflection multipliers from 0 to 64. |
| `FogColor`, `FogDensity`, `FogHeight`, `FogFalloff` | sRGB color, density from 0 to 2, base elevation in metres and falloff from 0 to 10. |

```csharp
if (RenderSettings.HasLighting)
{
    RenderSettings.SkyRotation = 35f;
    RenderSettings.FogDensity = 0.012f;
}
```

## See also

[Light](Light.md) · [Color](Color.md) · [Shaders](../Assets/Shaders.md)
