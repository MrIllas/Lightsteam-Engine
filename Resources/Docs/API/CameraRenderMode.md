# CameraRenderMode

**Namespace**  `Lightsteam`
**Underlying type**  int

When and where a [Camera](Camera.md#rendermode) renders.

## Example

Inside `Start` with `using Lightsteam;` in the file.

```csharp
// Assign a second camera to a public Camera field named minimap.
minimap.RenderMode = CameraRenderMode.Always;
minimap.Depth = 1;
minimap.ViewportRect = new Rect(0.75f, 0, 0.25f, 0.25f);
```

## MainOnly

`MainOnly = 0`

Renders to the screen only while it is the [main camera](Camera.md#main). The default value.

## Always

`Always = 1`

Renders to the screen whenever it is active, together with the main camera.

## RenderTexture

`RenderTexture = 2`

Renders to its [TargetTexture](Camera.md#targettexture) instead of the screen. The main camera cannot use this value.

## See also

[Camera](Camera.md) · [RenderTexture](RenderTexture.md) · [Game](../Editor/Game.md#cameras)
