# ShaderPropertyType

**Namespace**  `Lightsteam`
**Underlying type**  int

The kind of value that a [ShaderProperty](ShaderProperty.md) holds.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
var material = gameObject.GetComponent<MeshRenderer>().SharedMaterial;
foreach (var property in material.Shader.Properties)
{
    if (property.Type == ShaderPropertyType.Texture)
        Debug.Log(property.Name);
}
```

## Float

`Float = 0`

A number. Use `SetFloat` and `GetFloat`.

## Range

`Range = 1`

A number with a slider between two limits. Use `SetFloat` and `GetFloat`.

## Int

`Int = 2`

A whole number. Use `SetInt` and `GetInt`.

## Toggle

`Toggle = 3`

A checkbox stored as 0 or 1.

## Color

`Color = 4`

An sRGB color. Use `SetColor` and `GetColor`.

## Vector

`Vector = 5`

Four numbers without color conversion. Use `SetVector` and `GetVector`.

## Texture

`Texture = 6`

A texture, declared as `2D` in the shader. Use `SetTexture` and `GetTexture`.

## See also

[ShaderProperty](ShaderProperty.md) · [Material](Material.md) · [Shader properties](../Assets/Shaders.md#properties)
