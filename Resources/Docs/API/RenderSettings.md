# RenderSettings

**Namespace**  `Lightsteam`
**Inherits**  System.Object

Controls lighting for the current scene. Edit its saved environment in
[View → Rendering → Lighting](../Editor/Lighting.md). Set the pipeline,
graphics profiles and quality budgets under
[Project Settings → Graphics](../Editor/Project-Settings.md#graphics).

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
| `Daylight`, `FollowSun` | Daylight multiplier from 0 to 8 and whether its sun and glow follow the selected directional light. |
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

In Rasterized and Ray-tracing projects, assign a scene `.lighting` asset in
**Lighting**. With no custom skybox, enable
**Atmospheric scattering** to link the sun, sky and environment. Turbidity
controls haze. **Cloud layer**, **Volumetric fog** and **Light shafts** can each
run independently. Set `VolumeDensity` and `VolumeDistance` for the scene.
Use **Volumetric steps** in the [graphics profile](../Editor/Project-Settings.md#graphics)
to control the sampling budget.

**Dynamic diffuse GI** traces one diffuse bounce on a 5 × 4 × 5 probe grid.
Use `GICenter` and `GISpacing` to cover the play area. Set **GI probes per frame**
in the graphics profile. A budget of five probes per frame visits the base
grid in 20 frames. With two detail grids, up to 154 probes share the budget.
Outside the grid or where samples are unavailable, the renderer uses baked
lighting or the environment.
Each probe uses 32 rays and six axial visibility tests. The CPU evaluates mesh
geometry and low-resolution material colors. GPU-only displacement and
procedural emission are outside this approximation.

`GIAdaptive` enables automatic grid refinement near occluders. Use
`VolumetricClouds`, `CloudHeight`, `CloudDepth` and `CloudShadows` with
`Clouds`. `AerialPerspective` controls distance haze with the atmosphere.

## Hardware ray tracing

`static bool RayQueriesSupported { get; }`

Returns `true` when the Ray-tracing pipeline is active and the device supports
Vulkan ray queries. Rasterized and Polyx return `false`. The check works
without a linked scene lighting asset.

```csharp
if (Graphics.Pipeline == GraphicsPipeline.RayTracing && !RenderSettings.RayQueriesSupported)
{
    Debug.Log("Ray queries are unavailable. Forward+ lighting remains active.");
}
```

Set shadows, reflections, diffuse bounce, sampling and ray distance in the
[Ray-tracing graphics profile](../Editor/Project-Settings.md#graphics).
New Ray-tracing profiles enable all three effects. A profile can disable
individual effects even when the device supports them. During Play, switch
between available configurations with [Graphics.ProfileId](Graphics.md#profileid).

## See also

[Light](Light.md) · [Color](Color.md) · [Shaders](../Assets/Shaders.md)
