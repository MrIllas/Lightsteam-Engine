# CameraClearFlags

**Namespace**  `Lightsteam`
**Underlying type**  int

What a [Camera](Camera.md#clearflags) clears in its rectangle before it draws.

## Example

Inside `Start` with `using Lightsteam;` in the file.

```csharp
Camera.Main.ClearFlags = CameraClearFlags.SolidColor;
Camera.Main.BackgroundColor = Color.Black;
```

## SolidColor

`SolidColor = 0`

Fills the image with [BackgroundColor](Camera.md#backgroundcolor) and clears depth. The default value.

## Skybox

`Skybox = 1`

Draws the assigned [Skybox](Skybox.md) and clears depth. BackgroundColor shows if the sky is missing.

## DepthOnly

`DepthOnly = 2`

Keeps the picture of earlier cameras and clears depth, so this camera draws on top of it.

## DontClear

`DontClear = 3`

Keeps both. Objects from earlier cameras can hide what this one draws.
Use matching grids and effects for cameras that share depth. See the
[camera stacking constraints](Camera.md#profile).

## See also

[Camera](Camera.md) · [Skybox](Skybox.md)
