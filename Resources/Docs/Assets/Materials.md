# Materials

A material stores a [shader](Shaders.md) and the values of its properties. Choose **New > Material** in the [Library](../Editor/Library.md) to create one with the Lightsteam/Lit shader. Assign it to the **Mesh renderer** of an object in the [Inspector](../Editor/Inspector.md).

## Editing

Select a material in the Library or expand **Mesh Renderer** on an object. Changes show at once, can be undone and are saved with the project. They affect every object that uses the material. Use **Make Unique** to give each selected renderer its own copy. The copy appears beside the original, or in Assets for a read-only package material.

| Lightsteam/Lit property | Meaning |
| --- | --- |
| `color` | Tint. Its alpha is the opacity when blending is on. |
| `albedo` | Texture multiplied by the color. |
| `specular` | Strength of the highlights. |
| `smoothness` | Size of the highlights. Higher values make them smaller and sharper. |
| `emission` | Color added without any light. |

Lightsteam/Unlit has only `color` and `albedo` and ignores lights.

When you switch shaders, the material keeps values whose names the new shader does not use. They return when you switch back.

## Render state

A material can override three settings of its shader:

- **Blend** decides how the surface mixes with what is behind it. See [BlendMode](../API/BlendMode.md).
- **Cull** decides which side of the triangles is hidden. See [CullMode](../API/CullMode.md).
- **Depth write** decides whether the surface hides what is drawn behind it later.

For transparency, such as glass, use Alpha blending, turn off depth writes and lower the alpha of the color.

## Scripts

`MeshRenderer.SharedMaterial` returns the assigned material. Editing it affects every object that uses it. `MeshRenderer.Material` makes a private copy the first time you read it. From then on, both properties return that copy on this renderer. Inspector edits during Play use private copies. If you [keep the renderer](../Editor/Inspector.md#keep-on-stop), the editor saves changed material properties in a new material when you stop.

To tint one object that uses Lightsteam/Lit, edit its private copy.

```csharp
var renderer = gameObject.GetComponent<MeshRenderer>();
renderer.Material.SetColor("color", Color.Red);
renderer.Material.SetFloat("smoothness", 0.8f);
```

To replace the surface with transparent glass, assign a new material.

```csharp
var renderer = gameObject.GetComponent<MeshRenderer>();
var glass = new Material(Shader.Find("Lightsteam/Unlit"));
glass.Blend = BlendMode.Alpha;
glass.Color = new Color(0.6f, 0.8f, 1f, 0.4f);
glass.DepthWrite = false;
renderer.SharedMaterial = glass;
```

A setter fails if the shader has no property with that name or the type does not match. Check with `HasProperty` first. See [Material](../API/Material.md) for every method.

[Shaders](Shaders.md) · [MeshRenderer](../API/MeshRenderer.md)
