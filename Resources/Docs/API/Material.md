# Material

**Namespace**  `Lightsteam`
**Inherits**  [Resource](Resource.md)

A shader, property values and render state for a surface. Assign a material asset to a script field or get it through [MeshRenderer](MeshRenderer.md). Read `renderer.Material` for a private copy or `renderer.SharedMaterial` to edit the current instance in place. Play changes are discarded on Stop.

## Example

Inside a behaviour callback on an object using Lightsteam/Lit.

```csharp
var paint = gameObject.GetComponent<MeshRenderer>().Material;
paint.Color = Color.Red;
int gloss = Shader.PropertyToID("smoothness");
if (paint.HasProperty(gloss))
    paint.SetFloat(gloss, 0.8f);
```

## Constructor

`Material(Shader shader)` creates a runtime material with the shader's defaults.

`Material(Material source)` copies another material's shader, values and render state. Assign the result to a renderer to display it.

## Find

`static Material Find(string id)` looks up a registered asset by UUID. Returns null when absent or of another type.

## Name

`string Name { get; }` is the material's display name.

## Shader

`Shader Shader { get; set; }` selects the [Shader](Shader.md). Read `material.Shader.Properties` for its exposed inputs. Changing shaders retains stored values by name.

## Color

`Color Color { get; set; }` accesses the property named `color`.

## MainTexture

`Texture MainTexture { get; set; }` accesses the texture named `albedo`.

## Blend

`BlendMode Blend { get; set; }` accepts Opaque, Alpha, Premultiplied, Additive, AlphaAdditive or Multiply. Blended surfaces draw after opaque ones, back to front.

## Cull

`CullMode Cull { get; set; }` accepts Back, Front or Off. Off draws both sides.

## DepthWrite

`bool DepthWrite { get; set; }` controls depth buffer writes. For transparent glass, try Alpha blending, a color with alpha below one and depth writes disabled.

## ResetRenderState

`void ResetRenderState()` removes all three overrides and restores the shader's settings.

## HasProperty

`bool HasProperty(string name)` checks whether the shader uses this name. Property methods also accept an `int nameID` from [Shader.PropertyToID](Shader.md#propertytoid). Use the matching type for each input.

## ResetProperty

`void ResetProperty(string name)` removes one override. The shader default applies to exposed properties. Other uniforms can use a global again.

## SetFloat

`void SetFloat(string name, float value)`

Sets a scalar, including a Range value.

## GetFloat

`float GetFloat(string name)`

Returns the material value as `float`.

## SetInt

`void SetInt(string name, int value)`

Sets an integer or a numeric toggle.

## GetInt

`int GetInt(string name)`

Returns the material value as `int`.

## SetVector

`void SetVector(string name, Vector4 value)`

Sets four raw components without color conversion.

## GetVector

`Vector4 GetVector(string name)`

Returns the material value as `Vector4`.

## SetColor

`void SetColor(string name, Color value)`

Sets an sRGB color, converted to linear RGB for shading.

## GetColor

`Color GetColor(string name)`

Returns the material value as `Color`.

## SetMatrix

`void SetMatrix(string name, Matrix4x4 value)`

Sets a runtime matrix for a float4x4 uniform.

## GetMatrix

`Matrix4x4 GetMatrix(string name)`

Returns the material value as `Matrix4x4`.

## SetTexture

`void SetTexture(string name, Texture value)`

Sets a texture reference.

## GetTexture

`Texture GetTexture(string name)`

Returns the material value as `Texture`. Built-in fallback textures have no registered asset and return null.

## Destroy

`void Destroy()` releases a script-created material. Remove its assignments first. Assets cannot be destroyed. Renderer-owned copies are managed by the renderer.

[Editing materials](../Assets/Materials.md) · [Shader globals](Shader.md#globals)
