# RenderSettings

**Namespace**  `Lightsteam`

Static lighting settings for the active scene. To edit the saved value, select the scene root in the Hierarchy and use **Inspector > Lighting > Ambient light**.

## AmbientLight

`static Color AmbientLight { get; set; }` sets the light that reaches all lit surfaces. Supply RGB channels from 0 to 1. Alpha is ignored. The built-in Unlit shader ignores ambient light.

```csharp
RenderSettings.AmbientLight = new Color(0.15f, 0.18f, 0.25f);
```

Custom HLSL shaders can read the linear value with `GetAmbientLight()` from `Lightsteam.hlsl`.

[Light](Light.md) · [Shaders](../Assets/Shaders.md)
