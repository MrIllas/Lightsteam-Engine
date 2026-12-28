# Lighting

Open **View > Rendering > Lighting**. A new Standard 3D project starts with
`Assets/Scenes/Main.lighting`. The scene references it by asset ID. The sky, ambient
color, environment intensity, sun selection and fog live in that file. Lights and
local reflection probes are scene objects with transforms.

## Set up the environment

1. Open a scene. For an older scene, click **New lighting asset** to copy its camera
   environment and ambient color into a new file. You can also drag a Lighting asset
   from the Library into **Lighting asset**. Save the scene to keep its reference.
2. In **Environment**, choose **Built-in daylight** or assign a [Skybox](../API/Skybox.md).
   Use a 2:1 panorama or all six faces. HDR panoramas preserve values above white.
   For an LDR panorama enable **Environment** in the [Texture Inspector](../Assets/Import.md#textures).
3. Select a directional light as **Sun**. Its rotation, color, intensity and shadow
   controls edit the actual light. Automatic selection uses the brightest active
   directional light. **Follow sun** moves the built-in solar disk with the light.
   A photograph keeps its own sun, so align it with **Sky rotation**.
4. Adjust **Diffuse light** and **Reflections** independently. The sky multiplier,
   tint and rotation affect both the background and the light it supplies.
   Set daylight to zero with no Skybox assigned to use just the ambient color.
5. Set fog density and base height. A falloff of zero gives uniform fog. Increase
   falloff to clear the air at higher elevations.

Changes to a shared Lighting asset affect every scene using it. Give scenes separate
assets to edit them independently. A sun belongs to its scene. A missing or inactive
sun falls back to automatic selection.

## Check the views

Scene and Game share the linked environment. Scene keeps independent navigation.
Use **Draw mode > Effects** in the Scene toolbar to preview lighting, sky, fog and post-processing.
These switches affect the editor view only. For a visible Game sky choose
**Clear Flags > Skybox**. A solid color camera can still use environment lighting.
Depth-only and preserving overlays keep the background beneath them.

An orthographic view uses a virtual 60° vertical sky angle while geometry retains
orthographic projection. For a separate portrait or camera feed, enable
[Override Scene Lighting](../API/Camera.md#overrideenvironment) and choose a camera
sky and fog. Use **Diagnostics** to find active light counts and camera overrides.
Use [RenderSettings](../API/RenderSettings.md) for temporary changes during Play.

## Local reflections

Add **Lighting > Reflection Probe** to an object with a Transform. Move it to the
capture point. Set the world-aligned **Box half size** in metres. Assign a filtered
panorama or click **Capture reflection**. Capture renders six views without recursive
reflections and imports a new HDR panorama beside the Lighting file. Save the scene.
Recapture after changing nearby scenery.

Use **Reflections** to find the probes in a scene. The renderer selects up to two
boxes per receiver using its bounds center and probe priority. A fragment outside the
selected boxes uses the sky. Increase the blend distance to soften the boundary.
For very large meshes spanning multiple rooms, split the geometry at room boundaries
so each receiver can select its local pair.

## Baked lighting

Use **Baked** to [generate or import diffuse lighting](../Assets/BakedLighting.md).
Lightmaps and diffuse probe samples supply indirect light. Direct lights and shadows
remain live. Reflection captures supply glossy reflections separately.
