# BlendMode

**Namespace**  `Lightsteam`
**Underlying type**  int

Selects how [Material.Blend](Material.md#blend) combines a surface with what is behind it. Every mode except Opaque draws after opaque objects, farthest first.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
var glass = gameObject.GetComponent<MeshRenderer>().Material;
glass.Blend = BlendMode.Alpha;
glass.DepthWrite = false;
glass.Color = new Color(0.6f, 0.8f, 1f, 0.4f);
```

## Opaque

`Opaque = 0`

Replaces what is behind the surface. Same as `Blend Off` in a shader.

## Alpha

`Alpha = 1`

Mixes by the alpha of the surface. Same as `Blend SrcAlpha OneMinusSrcAlpha`.

## Premultiplied

`Premultiplied = 2`

Mixes by alpha when the color is already multiplied by it. Same as `Blend One OneMinusSrcAlpha`.

## Additive

`Additive = 3`

Adds the color and ignores alpha. Same as `Blend One One`.

## AlphaAdditive

`AlphaAdditive = 4`

Adds the color multiplied by alpha. Same as `Blend SrcAlpha One`.

## Multiply

`Multiply = 5`

Multiplies what is behind by the color, which darkens it. Same as `Blend DstColor Zero`.

## See also

[Material](Material.md) · [CullMode](CullMode.md) · [Render states](../Assets/Shaders.md#render-states)
