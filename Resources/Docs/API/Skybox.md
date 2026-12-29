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
		camera.OverrideEnvironment = true;
		camera.Skybox = day;
		camera.ClearFlags = CameraClearFlags.Skybox;
	}
}
```

A missing sky or face falls back to [Camera.BackgroundColor](Camera.md#backgroundcolor).

## IrradianceIntensity

`float IrradianceIntensity { get; set; }`

Controls diffuse lighting from a panorama on [PBR materials](../Assets/Materials.md#metallic-and-roughness). Enable [Environment](../Assets/Import.md#textures) on an sRGB panorama to bake the lighting. [Radiance HDR panoramas](../Assets/Import.md#hdr-panoramas) bake automatically and preserve linear brightness above 1. The renderer also filters six-face skies for diffuse and glossy lighting.

## SpecularIntensity

`float SpecularIntensity { get; set; }`

Controls the strength of panorama reflections. The material's roughness determines how sharp they appear.

Both intensities default to 0 and accept finite, nonnegative values. Cameras using [scene lighting](../Editor/Lighting.md) take both intensities from the scene. The Skybox values apply to cameras with their own environment. Changes from scripts reset when Play stops.

```csharp
var sky = Camera.Main?.Skybox;
if (sky != null)
{
    sky.IrradianceIntensity = 0.65f;
    sky.SpecularIntensity = 1.4f;
}
```

## Local reflections

Use [Reflection Probe components](../Editor/Lighting.md#local-reflections) for new scenes. If the scene has no active local probes, the Skybox can supply the two maps below.

`float PrimaryProbeIntensity { get; set; }`

`float SecondaryProbeIntensity { get; set; }`

In the Skybox Inspector, set **Primary Center** to the desired world position and **Primary Extents** to the distance from that center to each wall. A room 10 units wide, 6 high and 8 deep has extents of 5, 3 and 4.

Open the scene in Edit mode. Choose **Capture primary reflection** to render six views at the center, filter the result by roughness and assign a new 1024 × 512 HDR panorama beside the Skybox asset. The capture uses visible scene geometry, direct lights and the sky. It excludes particle emitters, existing local reflections and screen effects. Hide objects you want to exclude before capture. The preview shows the assigned panorama. Repeat the process for the secondary box.

You can also assign an imported panorama to **Primary Probe**. Use a world-aligned panorama with the same orientation as an unrotated sky. The room remains fixed when the global sky rotates.

**Primary Fade** controls how far inside the box the reflection starts to fade. Zero gives a hard boundary. The primary box takes precedence over the secondary box. Place the second box around the neighboring space and overlap the two at a doorway. Any remaining weight goes to the global panorama. A missing map or a probe intensity of zero skips that box.

Both probe intensities default to 1. Script overrides accept finite, nonnegative values and reset on Stop. The volumes affect PBR and shaders that call [SampleReflection](../Assets/Shaders.md). Recapture after moving objects or changing lights. Use [baked lighting](../Assets/BakedLighting.md) for diffuse bounce on surfaces and moving characters.

### Live reflection probes

Add a **Reflection Probe** to a scene object and choose its capture mode.
The box extents and fade still control which receivers use it.

- **Baked** uses the authored panorama and is the default.
- **Realtime** shares a cube across Standard 3D views. One face of one due probe
  updates per frame. `Refresh Frames` is the minimum interval between faces.
  The previous completed cube stays visible during refresh. Until all six faces
  are ready, assign a baked texture or rely on the environment.
- **Planar** reflects a view across the object's local Y plane. Align the object
  with the mirror or water. `Plane Tolerance` limits the receiving band in metres.
  A view updates the highest priority visible plane, breaking ties by proximity.

Live captures exclude recursive local reflections, particles and camera effects.
Set **Capture Size** to the face or plane resolution in pixels. A realtime probe
keeps up to two six-face HDR atlases, so start at 128 and increase selectively.

## Find

`static Skybox Find(string id)`

Returns the registered Skybox with this [ID](Resource.md#id) or null. Include dynamically chosen assets in the build.

## See also

[Camera](Camera.md#skybox) · [CameraClearFlags](CameraClearFlags.md) · [Skyboxes in the editor](../Editor/Game.md#skyboxes)
