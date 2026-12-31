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
   directional light. **Follow sun** moves the built-in sun and its glow with the light,
   including the light they add to surfaces and reflections. A scene without a Lighting
   asset, such as a new one you have not saved, always follows its brightest directional light.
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
Use the **Draw mode** menu in the Scene toolbar to preview lighting, sky and fog, and the menu beside it
for [post-processing](Post-Processing.md#choose-what-the-scene-view-shows). These switches affect the editor view only. For a visible Game sky choose
**Clear Flags > Skybox**. A solid color camera can still use environment lighting.
Depth-only and preserving overlays keep the background beneath them.

An orthographic view uses a virtual 60° vertical sky angle while geometry retains
orthographic projection. For a separate portrait or camera feed, enable
[Override Scene Lighting](../API/Camera.md#overrideenvironment) and choose a camera
sky. That view has no fog. Use **Diagnostics** to find active light counts and camera overrides.
Use [RenderSettings](../API/RenderSettings.md) for temporary changes during Play.

## Outdoor sky and indirect light

In a Standard 3D view, choose **Built-in daylight** and enable **Atmospheric scattering**.
Assign a directional light as the sun and rotate it to change the sky and direct light
together. Increase **Turbidity** for a hazier horizon. A custom Skybox supplies its
own sky. **Cloud layer** works with either source.

Enable **Volumetric fog** for depth through the air or **Light shafts** for visible
sunlight between shadow casters. Each works independently. Try a short
**Scattering distance** before increasing **Ray steps**. Both effects share these steps.

For moving lights or emissive objects, enable **Dynamic diffuse GI**. Place **Grid center**
inside the play area and adjust **Probe spacing**. The grid spans four spacings across,
three high and four deep. Six axial visibility tests reduce bleeding across walls.
At five **GI probes per frame** in **Project Settings > Graphics**, the base grid takes 20 frames to refresh. Choose
**Refine near occluders** or add up to two detail volumes to concentrate probes
at doors and thin walls. Each volume adds a 3 × 3 × 3 grid to the update budget.
Check CPU time in **Diagnostics**. Keep the [bake](../Assets/BakedLighting.md) for
areas outside the grid. The CPU samples material textures at reduced resolution and
cannot follow custom vertex motion or emission computed only in the shader.

For a thick cloud layer, enable **Volumetric clouds** under **Cloud layer**.
Adjust **Cloud base** and **Layer thickness** to keep the camera below or within
the clouds. **Cloud shadows** darken sunlit surfaces. **Aerial perspective**
adds distance haze to the built-in atmosphere. **Add local fog** places a fog
box in the scene. The view supports four boxes.

## Hardware ray tracing

Choose **Ray-tracing** in [Project Settings > Graphics](Project-Settings.md#graphics).
Restart the engine and edit the active graphics profile. Start with **Half resolution**
and one sample per pixel. Toggle one effect at a time. In **Lighting > Diagnostics**,
check which effects ran for the last render of each camera and the GPU time for ray queries.
The full frame also pays for depth, surface shading and any active shadow maps.

- Enable **Ray-traced shadows** for up to four shadow-casting lights. Enable **Shadows**
  on each light. Increase the sun diameter or area light dimensions to soften
  edges. Other shadowed lights continue to use the atlas.
- **Ray-traced reflections** can see objects outside the camera image. Start
  with a smooth metal. A mirror works even in a room with the sky and probes
  disabled. Increasing **Samples per pixel** also samples more directions
  on glossy materials. Rough surfaces and misses retain environment lighting.
- **Ray-traced diffuse bounce** samples indirect light from nearby surfaces.
  It can run with or without the dynamic probe grid. A filter combines samples
  from nearby points on the same surface to reduce speckles. Small, bright
  emitters can still cause noise. Increase ray samples if the frame budget permits.

The ray geometry includes opaque and cutout meshes. Eligible devices sample up
to 64 distinct imported texture views for color, coverage, emission and metallic
roughness. Additional textures and devices without nonuniform image indexing use
8 × 8 samples. Check **Ray hit textures** under **Diagnostics** and inspect leaf
cutouts, custom vertex deformation and procedural emission in motion. For moving meshes and custom pigment, see [secondary ray hits](../Assets/Shaders.md#controlling-secondary-ray-hits). Transparent objects do not enter the ray geometry. **Ray surface inputs** shows **Mesh and material only** if the device cannot write vertex data for custom ray geometry.
All three switches start enabled. Without Vulkan ray queries the same player keeps
Forward+ lighting. Games can [switch graphics profiles](../API/Graphics.md) to
adjust quality within their pipeline.

## Local reflections

Add **Lighting > Reflection Probe** to an object with a Transform. Move it to the
capture point. Set the world-aligned **Box half size** in metres. Assign a filtered
panorama or click **Capture reflection**. Capture renders six views without recursive
reflections and imports a new HDR panorama beside the Lighting file. Save the scene.
Recapture after changing nearby scenery.

For moving scenery, select **Realtime** on the probe. The renderer shares one face
update per frame across cameras. It uses the previous complete capture or a baked
fallback while the new six faces fill. For water or a mirror, choose **Planar (local Y)**,
align local Y with the reflecting surface normal and place the origin on that surface.
Set the tolerance to cover small displacements such as ripples. One plane is rendered
per Standard view. Priority wins, then distance. See [live reflection probes](../API/Skybox.md#live-reflection-probes).

Use **Reflections** to find the probes in a scene. The renderer selects up to two
boxes per receiver using its bounds center and probe priority. A fragment outside the
selected boxes uses the sky. Increase the blend distance to soften the boundary.
For very large meshes spanning multiple rooms, split the geometry at room boundaries
so each receiver can select its local pair.

## Baked lighting

Use **Baked** to [generate or import diffuse lighting](../Assets/BakedLighting.md).
Lightmaps and diffuse probe samples supply indirect light. Direct lights and shadows
remain live. Reflection captures supply glossy reflections separately.
