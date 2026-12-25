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

Light that reaches every surface from all directions. Use channels from 0 to 1. Alpha is ignored. Lightsteam/Unlit ignores it. Custom shaders read the linear value with `GetAmbientLight()`. Stop restores the saved value. New scenes use (0.35, 0.37, 0.42).

## See also

[Light](Light.md) · [Color](Color.md) · [Shaders](../Assets/Shaders.md)
