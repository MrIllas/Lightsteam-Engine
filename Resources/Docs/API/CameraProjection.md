# CameraProjection

**Namespace**  `Lightsteam`
**Underlying type**  int

How a [Camera](Camera.md#projection) maps the scene to its image.

## Example

Inside `Start` with `using Lightsteam;` in the file.

```csharp
Camera.Main.Projection = CameraProjection.Orthographic;
Camera.Main.OrthographicSize = 8;
```

## Perspective

`Perspective = 0`

Distant objects look smaller. [FieldOfView](Camera.md#fieldofview) sets the lens. The default value.

## Orthographic

`Orthographic = 1`

Objects keep their size at any distance, for maps and 2D games. [OrthographicSize](Camera.md#orthographicsize) sets the visible height.

## See also

[Camera](Camera.md)
