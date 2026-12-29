# RenderTexture

**Namespace**  `Lightsteam`
**Inherits**  [Texture](Texture.md)

A Library asset that receives a camera, canvas or shader-generated image. All consumers of the asset share its output. Set resolution, sampling, depth and update frequency in the [Library Inspector](../Editor/Game.md#camera-feeds).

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

## Generator

`Shader Generator { get; set; }`

Choose a project [shader](../Assets/Shaders.md) with `#pragma generate` to produce the texture on the GPU. Other shaders are rejected. A generator owns the output while assigned. Cameras and canvases cannot write to it. Assign null to let them write again.

A visible consumer requests generation when it uses the texture. **Every Frame** updates at most once per frame. **Every N Frames** waits for the configured number of frames. **Manual** generates once on first use and refreshes after a parameter or generator change. A script override resets when Play stops.

## Parameter

`float Parameter { get; set; }`

The finite scalar passed to the generator, initially 0. Negative values are allowed. Set this to control the effect without editing the shared shader. It resets when Play stops.

Assign a generated texture and a monitor that uses a material with an `albedo` property.

```csharp
public RenderTexture signal;
public MeshRenderer monitor;

public override void Start()
{
    signal.Parameter = 0.5f;
    monitor.SetTexture("albedo", signal);
}
```

## Find

`static RenderTexture Find(string id)`

Returns the registered Render Texture with this [ID](Resource.md#id) or null. Include dynamically chosen assets in the build.

## See also

[Camera](Camera.md#targettexture) · [Texture](Texture.md) · [Camera feeds](../Editor/Game.md#camera-feeds)
