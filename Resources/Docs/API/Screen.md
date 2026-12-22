# Screen

**Namespace**  `Lightsteam`
**Inherits**  System.Object

Query the camera image size and change an exported player's window. Coordinates use logical Game pixels with the origin at the top left. The editor reports the last visible Game image size, falling back to project dimensions before the first image.

## Example

Inside `Update` with `using Lightsteam;` in the file.

```csharp
if (Input.GetKeyDown(Key.F11)) Screen.Fullscreen = !Screen.Fullscreen;
var center = new Vector2(Screen.Width * 0.5f, Screen.Height * 0.5f);
```

## Width

`static int Width { get; }`

Width of the Game image in pixels, excluding editor panels and window borders.

## Height

`static int Height { get; }`

Height of the Game image in pixels, excluding editor toolbars.

## Fullscreen

`static bool Fullscreen { get; set; }`

Gets or requests fullscreen mode for the player window. In the editor this returns false and ignores writes. A display change may take effect on a subsequent frame.

## SetResolution

`static void SetResolution(int width, int height)`

`static void SetResolution(int width, int height, bool fullscreen)`

Requests a player size from 320 × 180 through 16384 × 16384. Without `fullscreen` the current mode is retained. Fullscreen uses the closest supported display mode. An invalid size or failed display request raises `InvalidOperationException`. Requests in the editor are ignored. These changes do not rewrite project settings.

## See also

[Camera](Camera.md) · [Input](Input.md) · [Export](../Building/Export.md)
