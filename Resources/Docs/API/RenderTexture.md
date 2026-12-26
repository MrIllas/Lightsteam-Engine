# RenderTexture

**Namespace**  `Lightsteam`
**Inherits**  [Texture](Texture.md)

A Library asset that receives a camera image. Each asset owns one output shared by its cameras. Set resolution, sampling, depth and update frequency in the [Library Inspector](../Editor/Game.md#camera-feeds).

## Example

Assign the feed, an active secondary camera and a monitor mesh in the Inspector.

```csharp
using Lightsteam;

public class SecurityMonitor : Behaviour
{
	public RenderTexture feed;
	public Camera source;
	public MeshRenderer monitor;

	public override void Start()
	{
		source.TargetTexture = feed;
		source.RenderMode = CameraRenderMode.RenderTexture;
		monitor.Material.SetTexture("albedo", feed);
		source.Render();
	}
}
```

With Manual updates, call [Camera.Render](Camera.md#render) again whenever the view should refresh.

## Find

`static RenderTexture Find(string id)`

Returns the registered Render Texture with this [ID](Resource.md#id) or null. Include dynamically chosen assets in the build.

## See also

[Camera](Camera.md#targettexture) · [Texture](Texture.md) · [Camera feeds](../Editor/Game.md#camera-feeds)
