# CullMode

**Namespace**  `Lightsteam`
**Underlying type**  int

Selects which side of a triangle [Material.Cull](Material.md#cull) hides.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
var leaf = gameObject.GetComponent<MeshRenderer>().Material;
leaf.Cull = CullMode.Off;
```

## Off

`Off = 0`

Draws both sides. Use it for thin surfaces such as leaves and cloth.

## Front

`Front = 1`

Hides the side that faces the camera and draws the inside.

## Back

`Back = 2`

Hides the side that faces away from the camera. The default of a shader without a `Cull` line.

## See also

[Material](Material.md) · [BlendMode](BlendMode.md) · [Render states](../Assets/Shaders.md#render-states)
