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

## Standard 3D scene lighting

In **Lighting**, assign a scene `.lighting` asset. With no custom skybox, enable
**Atmospheric scattering** to link the sun, sky and environment. Turbidity
controls haze. **Cloud layer**, **Volumetric fog** and **Light shafts** can each
run independently. Fog density, range and ray steps trade detail for cost.
The diagnostics show GPU times for the sky and participating media separately.

**Dynamic diffuse GI** traces one diffuse bounce on a 5 × 4 × 5 probe grid.
Set its center and spacing to cover the play area. A budget of five probes per
frame visits the base grid in 20 frames. With two detail grids, up to 154 probes share the budget. The camera falls back to the baked or
environment solution outside the grid and where samples are unavailable.
Each probe uses 32 rays and six axial visibility tests. The CPU evaluates mesh
geometry and low-resolution material colors. GPU-only displacement and
procedural emission are outside this approximation.

`GIAdaptive` enables automatic grid refinement near occluders. Use
`VolumetricClouds`, `CloudHeight`, `CloudDepth` and `CloudShadows` with
`Clouds`. `AerialPerspective` controls distance haze with the atmosphere.

## Hardware ray tracing

`RayQueriesSupported` reports device support even before a scene has a linked
lighting asset. Changes to the asset at runtime follow the same lifetime as
other scene lighting overrides.

```csharp
if (RenderSettings.HasLighting && RenderSettings.RayQueriesSupported)
{
    RenderSettings.RayHalfResolution = true;
    RenderSettings.RaySamples = 1;
    RenderSettings.RayShadows = true;
    RenderSettings.RayReflections = true;
    RenderSettings.RayGI = true;
}
```

| Property | Default | Meaning |
| --- | --- | --- |
| `RayShadows`, `RayReflections`, `RayGI` | false | Independent visibility, specular and single-bounce diffuse effects |
| `RayHalfResolution` | true | Half the width and height of the camera raster |
| `RaySamples` | 1 | 1 to 8 samples per traced pixel |
| `RayDistance` | 80 | Maximum distance in scene units, from 0.1 to 10,000 |
| `RaySunAngle` | 0.53 | Apparent sun diameter in degrees, from 0 to 30 |

See [Lighting](../Editor/Lighting.md#hardware-ray-tracing) for coverage and fallback behavior.

## See also

[Light](Light.md) · [Color](Color.md) · [Shaders](../Assets/Shaders.md)
