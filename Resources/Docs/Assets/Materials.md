# Materials

A material stores a [shader](Shaders.md) and its property values. Choose **New > Material**
in the [Library](../Editor/Library.md). New materials start with **Lightsteam/PBR**. Assign the material to a **Mesh renderer**
in the [Inspector](../Editor/Inspector.md). You can use any surface shader with any pipeline.

## Editing

Select a material in the Library or expand **Mesh Renderer** on an object. Changes show at once, can be undone and are saved with the project. They affect every object that uses the material. Use **Make Unique** to give each selected renderer its own copy. The copy appears beside the original, or in Assets for a read-only package material.

| Lightsteam/Lit property | Meaning |
| --- | --- |
| `color` | Tint. Its alpha is the opacity when blending is on. |
| `albedo` | Texture multiplied by the color. |
| `specular` | Strength of the highlights. |
| `smoothness` | Size of the highlights. Higher values make them smaller and sharper. |
| `emission` | Color added without any light. |

**Lightsteam/Unlit** combines `color` and `albedo` without lighting. Use `cutoff` to clip
transparent texels, **Multiply vertex color** to include the mesh tint and **Albedo uses UV1**
for the second UV set. The albedo scale, offset and rotation work as they do in PBR. The emission map uses UV0 independently of the albedo transform.

Choose **Lightsteam/Cel** for discrete light bands, highlights and rim lighting, **Lightsteam/Flat** for face lighting, or **Lightsteam/VertexLit** for lighting at vertices. These shaders can share a scene and work with all three [rendering pipelines](../Editor/Project-Settings.md#rendering). Polyx cameras support [texel splatting](../API/Camera.md#texelsplatting) in both projections and keep the orthographic pixel grid. All three pipelines can apply a palette to the whole image.

When you switch shaders, the material keeps values whose names the new shader does not use. They return when you switch back.

## Metallic and roughness

Choose **Lightsteam/PBR** for surfaces such as brushed steel, stone or painted metal. Start with `metallic` at 0 for paint or 1 for exposed metal. Lower `roughness` for sharper reflections. Add a [Skybox panorama](../API/Skybox.md#specularintensity) and raise its specular intensity to see the surroundings on the material.

| Property | Input |
| --- | --- |
| `color`, `albedo` | Base color tint and sRGB texture. Vertex color also contributes. |
| `metallicRoughness` | Linear data. Blue multiplies `metallic`, green multiplies `roughness`. Set each factor to 1 to use the map unchanged. |
| `normalMap`, `normalScale` | Linear tangent-space normals and strength. |
| `occlusionMap`, `occlusionStrength` | Linear red channel and strength of the occlusion effect. |
| `emission`, `emissionMap` | Emission tint multiplied by an sRGB texture. A black tint gives no emission. |
| `cutoff` | Discard pixels with alpha below this value. Use 0 for an opaque surface or try 0.5 for cutout leaves. |

Each map can use UV0 or UV1. Its transform has scale in XY and offset in ZW. Rotation uses radians. The albedo fields are `albedoUV`, `uvTransform` and `uvRotation`. Other maps use their property name followed by `UV`, `Transform` or `Rotation`, for example `normalMapUV`.

See [model import](Import.md#model-materials) for texture settings and how to keep edits when reimporting a material.

### Detail layers

For stone or cloth, assign a tiling sRGB texture to **Detail color** and turn on
**Enable detail color**. Mid-grey (128) preserves the base tint. Use lighter or darker
texels to add variation. For fine relief, assign a texture imported as a **Normal map**
to **Detail normal**, enable it and adjust **Detail normal strength**.

Both layers use UV0 with independent XY tiling and ZW offsets. The default transform repeats
each layer four times per axis. Enable **Mask detail with detail color alpha** to use the
alpha channel of **Detail color** for both layers, even if only normal detail is active.
Zero hides the detail and one reveals it. Disable both layers to skip all detail texture reads.

## Renderer overrides

Select one mesh in the scene and open **Mesh Renderer > Renderer overrides**. Check a property to copy its current value onto that renderer. Change the value, then uncheck it to follow the shared material again. **Clear all overrides** also removes values supplied by scripts. If you switch shaders and a value has an incompatible type, uncheck it before setting a replacement.

Objects can share one material and still have different tints. Compatible opaque meshes with only a `color` override can draw together in batches of up to 64. See [MeshRenderer](../API/MeshRenderer.md) for the corresponding script methods.

## Render state

A material can override three settings of its shader:

- **Blend** decides how the surface mixes with what is behind it. See [BlendMode](../API/BlendMode.md).
- **Cull** decides which side of the triangles is hidden. See [CullMode](../API/CullMode.md).
- **Depth write** decides whether the surface hides what is drawn behind it later.

For transparency, such as glass, use Alpha blending, turn off depth writes and lower the alpha of the color.

## Scripts

`MeshRenderer.SharedMaterial` returns the assigned material. Editing it affects every object that uses it. `MeshRenderer.Material` makes a private copy the first time you read it. From then on, both properties return that copy on this renderer. Inspector edits during Play use private copies. If you [keep the renderer](../Editor/Inspector.md#keep-on-stop), the editor saves changed material properties in a new material when you stop.

To tint one object without making a private material, set an override on the renderer. A color override on compatible opaque meshes can still share an instanced draw. Other overrides can require separate draws.

```csharp
var renderer = gameObject.GetComponent<MeshRenderer>();
renderer.SetColor("color", Color.Red);
renderer.SetFloat("smoothness", 0.8f);
renderer.ClearOverride("smoothness");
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
