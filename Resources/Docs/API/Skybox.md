# Skybox

**Namespace**  `Lightsteam`
**Inherits**  [Resource](Resource.md)

A camera background made from a panorama or six face textures. Configure tint, rotation and exposure in the [Skybox Inspector](../Editor/Game.md#skyboxes).

## Example

Assign a Skybox to the public field on this behaviour.

```csharp
using Lightsteam;

public class Daylight : Behaviour
{
	public Skybox day;

	public override void Start()
	{
		var camera = Camera.Main;
		if (camera == null) return;
		camera.Skybox = day;
		camera.ClearFlags = CameraClearFlags.Skybox;
	}
}
```

A missing sky or face falls back to [Camera.BackgroundColor](Camera.md#clearflags).

## Find

`static Skybox Find(string id)` returns the registered Skybox with this UUID or null. Include dynamically chosen assets in the build.
