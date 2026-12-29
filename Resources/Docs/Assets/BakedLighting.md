# Baked indirect lighting

Use a lightmap for a fixed surface and a grid of light probes for moving actors. Both
supply diffuse bounced light. Direct lights and shadows still run in real time. Use
[local reflection probes](../API/Skybox.md#local-reflections) for glossy reflections.

## Bake in Lightsteam

Open **View > Rendering > Lighting > Baked**. Choose an atlas size and sample count.
Use **Selected hierarchies only** to limit lightmap receivers. Eligible opaque geometry
can still block light. **Generate light probes** supplies diffuse lighting for moving
objects. Reduce spacing to capture smaller changes in light.

Choose **Bake indirect lighting**. The CPU job packs separate padded charts for static
geometry and its mesh LODs, evaluates sky visibility, emission and one diffuse bounce,
and leaves material UVs intact. You can cancel the job or discard its result. Choose
**Apply bake**, inspect indirect lighting and save the scene. Existing manually assigned
maps and probe grids are preserved. Rebuild when the panel reports stale lighting.

## Import a prepared bake

Prepare the lighting in your baking tool. Include bounced light, emissive lighting and
sky light weighted by visibility. Exclude direct lights that the engine draws in real
time, receiver albedo and display transforms. Store **linear irradiance divided by π**.
If the baking tool exports diffuse lighting for a white Lambertian material, the result
already includes this factor.

1. Import a PNG, TGA or compatible DDS atlas. Enable **Linear data** in its
   [Texture Inspector](Import.md#textures). Disable **Environment** and **Normal map**.
   For a peak value of 4, divide all atlas values by 4 before encoding and set
   **Lightmap gain** to 4 on the renderer.
2. Select a static mesh. Open **Mesh Renderer > Baked indirect light** and choose the
   **Lightmap atlas**. Select UV0 or UV1 only if the channel has valid lightmap charts.
   The renderer reads the coordinates without modifying the material.
3. Set **Atlas scale** and **Atlas offset**. For two objects sharing a texture side by
   side, use scale `(0.5, 1)` on each. Give the left object offset `(0, 0)` and the right
   object `(0.5, 0)`. The origin is at the lower left.
4. Save the scene. The scene stores each renderer's settings. The build includes its
   atlas in both loose and packed exports.

Keep UVs inside the unit square. Split vertices at UV seams, give every triangle area and
leave at least two atlas texels between charts. Dilate each chart into its padding to
prevent black borders. Preview the atlas and check the receiver in the Game view.

### Dedicated coordinates

If both UV sets carry material data, use **Import prepared data** to choose a project
JSON file. The following example describes a four-vertex quad. Assign the atlas first or
set `atlas` to its texture UUID in the file.

```json
{
  "uv": 2,
  "transform": [0.5, 1, 0.5, 0],
  "gain": 1,
  "coordinates": [0, 0, 1, 0, 1, 1, 0, 1]
}
```

Use one U,V pair per **imported mesh vertex**, in vertex order. The extra stream leaves
UV0, UV1 and shared geometry intact. The four transform values are X scale, Y scale,
X offset and Y offset. Set `uv` to 0 or 1 and omit `coordinates` to use an existing set.

## Light probes

Open **Lighting > Baked > Diffuse light probes** and choose a project JSON file in
**Import prepared data**. This grid covers a room from `(-2, 0, -2)` to `(2, 3, 2)`.

```json
{
  "origin": [-2, 0, -2],
  "spacing": [4, 3, 4],
  "size": [2, 2, 2],
  "samples": [
    [0.32, 0.18, 0.12], [0.18, 0.18, 0.20],
    [0.42, 0.30, 0.22], [0.30, 0.31, 0.34],
    [0.27, 0.15, 0.10], [0.13, 0.14, 0.17],
    [0.38, 0.28, 0.18], [0.24, 0.26, 0.32]
  ]
}
```

`origin` is the world position of the first probe. `spacing` gives the positive distance
between probes along each axis. `size` counts probes on X, Y and Z. Use 2 to 256 on each
axis and at most 262144 samples in total. List linear RGB samples with X changing
fastest, then Y, then Z. A `null` entry marks a missing probe.

The shader interpolates the eight neighbors at each shaded world position. Missing
samples contribute sky diffuse or ambient light. Positions outside the grid fall back
to the environment.
The scene stores imported data, so reimport after editing the JSON.

## Check the result

- A valid static lightmap takes priority over probes. Skinned actors and surfaces without a
  valid map for the current mesh LOD use the probe grid. Baked lighting replaces
  the environment diffuse contribution. A reflection probe still supplies specular light.
- Moving a mapped receiver or replacing its mesh can invalidate a bake. Replace the map
  or reimport prepared data. Use **Confirm refreshed bake** only after rebaking for that
  mesh and pose. Rebuild lighting manually after changing the sky, lights or nearby geometry.
- Under a uniform sky with fixed exposure, compare a grey card using the sky, probes and
  lightmap separately. Similar brightness checks that the bake scale is correct.
- Custom surface shaders receive the baked inputs automatically through
  [GetIndirectDiffuse](Shaders.md). Explicit vertex and fragment shaders must pass the
  lightmap UV to their lighting context.
