# Material

**Namespace**  `Lightsteam`
**Inherits**  [Resource](Resource.md)

A shader, its property values and its render state. Assign a material asset to a
script field or get it through [MeshRenderer](MeshRenderer.md) or
[ParticleEmitter](ParticleEmitter.md#material). Read `Material` for a private copy
or `SharedMaterial` to change every object that shares it. By default, Stop discards
changes made during Play. **Keep on Stop** can save a private copy for that component.

The property methods take a name or an ID from [Shader.PropertyToID](Shader.md#propertytoid). They throw `InvalidOperationException` when the shader has no such property or the type does not match. Check with [HasProperty](#hasproperty) first when the shader can vary.

## Example

Inside a behaviour callback on an object that uses Lightsteam/Lit.

```csharp
var paint = gameObject.GetComponent<MeshRenderer>().Material;
paint.Color = Color.Red;
int gloss = Shader.PropertyToID("smoothness");
if (paint.HasProperty(gloss))
    paint.SetFloat(gloss, 0.8f);
```

## Constructor

`Material(Shader shader)`

`Material(Material source)`

Creates a runtime material with the defaults of a shader, or copies the shader, values and render state of another material. Assign the result to a renderer to display it. A null argument throws `ArgumentNullException`.

## Name

`string Name { get; }`

Display name of the material.

## Shader

`Shader Shader { get; set; }`

The [Shader](Shader.md) that draws the material. It cannot be null.

When you change or reload a shader, compatible values and mesh renderer overrides
follow their material roles. For example, changing `[BaseColor] color` to
`[BaseColor] tint` keeps the assigned color. A texture follows its `[Albedo]` role
the same way. Other properties keep their stored values by name. Use the new
property name for calls such as `SetColor`, or use [Color](#color) to address the
base color independently of its name.

## Color

`Color Color { get; set; }`

The color property mapped to `[BaseColor]`, inferred for a standard `color` property. Throws `InvalidOperationException` when the shader has no such color.

## MainTexture

`Texture MainTexture { get; set; }`

The texture property mapped to `[Albedo]`, inferred for a standard `albedo` property. Throws `InvalidOperationException` when the shader has no such texture.

## Blend

`BlendMode Blend { get; set; }`

Overrides how the surface mixes with what is behind it. See [BlendMode](BlendMode.md).

## Cull

`CullMode Cull { get; set; }`

Overrides which side of the triangles is hidden. See [CullMode](CullMode.md).

## DepthWrite

`bool DepthWrite { get; set; }`

Overrides whether the surface writes to the depth buffer. Turn it off for transparent surfaces such as glass.

## Find

`static Material Find(string id)`

Returns the material asset registered under the UUID, or null when there is none.

## ResetRenderState

`void ResetRenderState()`

Removes the Blend, Cull and DepthWrite overrides, so the values of the shader apply again.

## HasProperty

`bool HasProperty(string name)`

`bool HasProperty(int nameID)`

Returns true when the shader uses the name.

## ResetProperty

`void ResetProperty(string name)`

`void ResetProperty(int nameID)`

Removes one value. A listed property returns to the default of the shader. Other uniforms can use a [global value](Shader.md#globals) again. A name without a stored value is ignored.

## SetFloat

`void SetFloat(string name, float value)`

`void SetFloat(int nameID, float value)`

Sets a number, including a Range value.

## GetFloat

`float GetFloat(string name)`

`float GetFloat(int nameID)`

Returns the current value.

## SetInt

`void SetInt(string name, int value)`

`void SetInt(int nameID, int value)`

Sets a whole number or a toggle.

## GetInt

`int GetInt(string name)`

`int GetInt(int nameID)`

Returns the current value.

## SetVector

`void SetVector(string name, Vector4 value)`

`void SetVector(int nameID, Vector4 value)`

Sets four numbers without color conversion.

## GetVector

`Vector4 GetVector(string name)`

`Vector4 GetVector(int nameID)`

Returns the current value.

## SetColor

`void SetColor(string name, Color value)`

`void SetColor(int nameID, Color value)`

Sets an sRGB color. The shader receives linear RGB.

## GetColor

`Color GetColor(string name)`

`Color GetColor(int nameID)`

Returns the current value.

## SetMatrix

`void SetMatrix(string name, Matrix4x4 value)`

`void SetMatrix(int nameID, Matrix4x4 value)`

Sets a `float4x4` uniform. Matrices are not saved with the material.

## GetMatrix

`Matrix4x4 GetMatrix(string name)`

`Matrix4x4 GetMatrix(int nameID)`

Returns the current value.

## SetTexture

`void SetTexture(string name, Texture value)`

`void SetTexture(int nameID, Texture value)`

Sets a texture. Null shows plain white.

## GetTexture

`Texture GetTexture(string name)`

`Texture GetTexture(int nameID)`

Returns the current value. Null when the property uses a built-in texture.

## Destroy

`void Destroy()`

Releases a material created by a script. Remove it from its renderers first. Using it afterwards throws `InvalidOperationException`. Assets cannot be destroyed, and a renderer releases its own private copy.

## See also

[MeshRenderer](MeshRenderer.md) · [Shader](Shader.md) · [BlendMode](BlendMode.md) · [Materials](../Assets/Materials.md)
