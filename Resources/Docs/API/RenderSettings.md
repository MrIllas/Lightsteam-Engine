# RenderSettings

**Namespace**  `Lightsteam`
**Inherits**  System.Object

Lighting that belongs to the current scene. To change the saved value, select the scene root in [Hierarchy](../Editor/Hierarchy.md) and use **Lighting > Ambient light** in the Inspector.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
RenderSettings.AmbientLight = new Color(0.15f, 0.18f, 0.25f);
```

## AmbientLight

`static Color AmbientLight { get; set; }`

The scene's ambient color. Lit uses it directly. PBR uses it when the sky provides no diffuse lighting. Unlit ignores it. Custom shaders can read the linear value with `GetAmbientLight()`. Use channels from 0 to 1. Alpha is ignored. Stop restores the saved value. New scenes use (0.35, 0.37, 0.42).

## See also

[Light](Light.md) · [Color](Color.md) · [Shaders](../Assets/Shaders.md)
