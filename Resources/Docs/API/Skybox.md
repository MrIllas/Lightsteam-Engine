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

A missing sky or face falls back to [Camera.BackgroundColor](Camera.md#backgroundcolor).

## IrradianceIntensity

`float IrradianceIntensity { get; set; }`

Controls diffuse lighting from a panorama on [PBR materials](../Assets/Materials.md#metallic-and-roughness). Enable [Environment](../Assets/Import.md#textures) on an sRGB panorama to bake the lighting. [Radiance HDR panoramas](../Assets/Import.md#hdr-panoramas) bake automatically and preserve linear brightness above 1. Six-face skies provide backgrounds only.

## SpecularIntensity

`float SpecularIntensity { get; set; }`

Controls the strength of panorama reflections. The material's roughness determines how sharp they appear.

Both intensities default to 0 and accept finite, nonnegative values. The settings affect every camera using this Skybox. Changes from scripts reset when Play stops.

```csharp
var sky = Camera.Main?.Skybox;
if (sky != null)
{
    sky.IrradianceIntensity = 0.65f;
    sky.SpecularIntensity = 1.4f;
}
```

## Local reflections

`float PrimaryProbeIntensity { get; set; }`

`float SecondaryProbeIntensity { get; set; }`

In the Skybox Inspector, assign a panorama to **Primary Probe**. Set **Primary Center** to the world position where you captured the panorama and **Primary Extents** to the distance from that center to each wall. A room 10 units wide, 6 high and 8 deep has extents of 5, 3 and 4. Use a world-aligned panorama with the same orientation as an unrotated sky. The room remains fixed when the global sky rotates.

**Primary Fade** controls how far inside the box the reflection starts to fade. Zero gives a hard boundary. The primary box takes precedence over the secondary box. Place the second box around the neighboring space and overlap the two at a doorway. Any remaining weight goes to the global panorama. A missing map or a probe intensity of zero skips that box.

Both probe intensities default to 1. Script overrides accept finite, nonnegative values and reset on Stop. The volumes affect PBR and shaders that call [SampleReflection](../Assets/Shaders.md). They use imported images, so moving objects and lighting changes require updated panoramas. Diffuse lighting still comes from the global environment or scene ambient.

## Find

`static Skybox Find(string id)`

Returns the registered Skybox with this [ID](Resource.md#id) or null. Include dynamically chosen assets in the build.

## See also

[Camera](Camera.md#skybox) · [CameraClearFlags](CameraClearFlags.md) · [Skyboxes in the editor](../Editor/Game.md#skyboxes)
