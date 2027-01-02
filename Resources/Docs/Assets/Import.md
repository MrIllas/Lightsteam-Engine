# Importing assets

Drop files from Windows Explorer onto the editor to copy them into the folder that is open in [Library](../Editor/Library.md). You can also place files in `Assets` yourself. The editor imports them and shows the result in the Library.

If a name is taken, the editor asks before changing anything. Choose for each conflict.

- **Skip** or **Escape** leaves the existing file alone.
- **Keep Both** imports a numbered copy with a new ID, such as `Stone 1.png`.
- **Replace** updates the existing file and keeps its ID. Objects using that asset see
  the change. Save or discard unsaved edits to the file first.

Stop Play and finish prefab editing to replace a file. For a folder with the same name or a
name reserved by a leftover `.meta` file, choose **Keep Both** or **Skip**.

## Update an asset

Save over a file in `Assets` from another program, or import the same file again and choose
**Replace**. The editor notices the change and updates the asset with its ID, so the scene keeps
its links. Changes made while the editor was closed load when you open the project. Changes made
during Play or prefab editing load afterwards.

Models keep more than their ID.

- **Meshes** are matched by name, so you can reorder, add or remove parts. If the number of
  parts stays the same, you can also rename them.
- **Materials** take new values from the file. Values, textures and shaders that you changed in
  the editor stay.
- **Embedded textures** update in place with their import settings. If you painted over one in
  the project, it stays and the new picture becomes a separate file.
- **Clip edits** stay on top of the new animation.

A `.gltf` model also updates when its buffer or image files change. If a file cannot be read, the
Console shows the reason and the last version stays in use.

A new part appears when you place the model again. Objects that are already in a scene do not
get it. An object whose part was removed from the file has no mesh until you assign one.

## Supported file formats

| Type | Drop onto the editor | Also imported from `Assets` |
| --- | --- | --- |
| Models | `.fbx`, `.dae`, `.glb`, `.gltf` | |
| Animation data | `.lsanim`, `.animator`, `.skeleton`, `.bonemask`, `.retarget`, `.motion`, `.timeline` | |
| Textures | `.png`, `.dds`, `.hdr` | `.tga` |
| [Audio](../Editor/Audio-Mixer.md) | .wav, .mp3, .flac, .ogg (Vorbis), .playlist | |
| Fonts | | `.ttf`, `.otf` |
| Scripts and shaders | `.cs`, `.shader`, `.lss` | |
| Documents | `.md`, `.markdown`, `.txt`, `.json` | |

- JPEG (`.jpg`) is not supported. Convert the image to PNG.
- For a multi-file glTF, copy the folder into `Assets` with its relative buffers intact. Dropping a single file copies only that file.
- Export glTF without Draco, Meshopt or quantized geometry. The importer names the extension when a file needs one it cannot read.
- Use PNG or JPEG textures in glTF. A file that requires WebP or KTX2 does not import. When the extension is optional and has no PNG or JPEG fallback, the model imports without that texture and the Console names the map.
- Models with a rig or animation clips create an [Animator](../Editor/Animator.md) on the root. Mesh children use the shared skeleton. Double-click a clip in the Library to open it in [Animation](../Editor/Animation.md).

Each imported file gets a `.meta` file with its ID. Keep the two together.

## Model size

One unit is one metre. The importer reads the unit stored in the file and converts the model. A cube modeled as 100 centimetres is one metre wide in the scene. If a model is too big or too small, often by 100 times, correct the unit or scale in the export settings of your modeling tool and import it again.

## Model axes

The engine is left-handed: +X is right, +Y is up and +Z is forward. FBX, glTF, OBJ and DAE files are right-handed, so the importer flips the X axis of their meshes, skeletons and animations. Text and other one-sided details read the same way as in your modeling tool. A point at X = 2 in a glTF file is at X = −2 in the scene. Extracting a model from the Vault to GLB flips it back.

Models imported by an earlier version look mirrored. Import them again.

## Using models

Double-click a model in the Library to show its meshes and animation clips. Drag the model into [Scene](../Editor/Scene.md) to place all of it. For static FBX and DAE files the nodes become game objects. A node with several meshes gets one child per mesh.

To use a simpler version of a static mesh at a distance, expand **Level of detail** on the [Mesh Renderer](../API/MeshRenderer.md#setlods). Assign a second mesh and the height on screen at which it should replace the original. Use matching pivots, scale and material UVs.

## Model materials

A new glTF or GLB import creates editable [materials](Materials.md) and extracts texture images.
New lit materials default to PBR in every pipeline. The importer uses the glTF defaults of 1 for both metallic and roughness when those factors are omitted. Authored metallic or roughness values,
packed metallic and roughness textures, normal maps, occlusion, emission, alpha masks, UV1
or texture transforms select [Lightsteam/PBR](Materials.md#metallic-and-roughness).
Explicitly unlit materials use Lightsteam/Unlit, including their base-color UVs, vertex colors
and alpha cutoff.

- PBR supports two UV sets, vertex color, tangent-space normal maps and per-map scale, offset and rotation. Export tangents with the model or let the importer generate them from the normal map's UV set.
- Alpha masks use `cutoff`. Blended materials use alpha blending with depth writes off. Double-sided surfaces disable back-face culling.
- The importer preserves each sampler's U and V wrap modes and its magnification, minification
  and mip filters. Changing **Point filter** resets both filter directions to your choice.

For FBX and DAE, the importer extracts embedded images. Place external images in `Assets` before importing the model. The importer resolves external images by file name. Keep names unique across folders. Check the Console for unresolved textures and enable **Normal map** on existing normal textures and **Linear data** on existing occlusion maps.

For separate metallic and roughness images, the importer packs their red channels into blue and green respectively. Use matching UV sets and wrap modes on both images. A single image assigned to both slots is treated as an existing packed map. The material still multiplies each channel by its scalar factor.

### Reimport materials

Materials update [with their model](#update-an-asset). To update only the materials, select the model in the Library and choose **Reimport materials**. Lightsteam updates imported values that still match the previous import. It preserves edited and removed properties, assigned textures and custom shader choices. This command keeps the original meshes and material links.

Keep the model and material `.meta` files. Older imports without recorded defaults, missing links and read-only materials are skipped. Edit these materials by hand or import a new copy of the model.

## Textures

Select a texture in the Library and change its import settings in the Inspector.

| Setting | When to use it |
| --- | --- |
| **Normal map** | Decode tangent-space normals as linear data and normalize them at every mip level. |
| **Alpha cutoff** | Enter a value from 0 to 1 that matches the cutout material. The importer adjusts mip alpha to keep nearby and distant foliage coverage as similar as the lower resolution allows. Use 0 to disable. |
| **Linear data** | Enable for metallic and roughness maps, occlusion and masks. Leave off for sRGB color, albedo and emission. |
| **Point filter** | Enable to keep individual texels sharp for pixel art. |
| **Wrap U**, **Wrap V** | Choose **Repeat** for tiled surfaces, **Clamp** to extend the edge texels or **Mirror** to alternate tile direction along each axis. |
| **Anisotropic** | Keep detail on angled floors and roads. New textures request up to 8× filtering when the device supports it and the texture uses linear filtering within and between mip levels. Existing textures retain their original filtering. |
| **Mipmaps** | Smaller copies of the texture reduce shimmer at a distance. Disable for unpadded atlases that bleed at their edges. New ordinary textures enable mipmaps by default. Existing assets without this setting keep them off. |
| **Compression** | Opt in to BC1 for opaque color or BC3 for textures with alpha. Keep it off for exact colors, pixel art and precision masks. Normal maps and lighting panoramas stay uncompressed. Devices without compatible BC sampling expand the baked mip levels to RGBA8. |
| **Environment** | Use a 2:1 sRGB panorama for [Skybox lighting](../API/Skybox.md#irradianceintensity). The importer filters reflections by roughness and bakes diffuse lighting into the smaller mip levels. This mode controls color space, filtering and mipmaps together. |

The glTF importer sets **Normal map** and **Alpha cutoff** for extracted normal and masked base-color textures. If a material uses a different threshold after editing, update the texture cutoff to match.

The editor stores ordinary color and data textures as uncompressed 8-bit RGBA. Large textures can increase build size and video memory use. Resize the source image if a smaller one gives the same result in the game.

### HDR panoramas

For a bright sky or studio light source, use a 2:1 equirectangular Radiance `.hdr` file. Choose RGBE encoding with horizontal scanlines. Both flat and run-length encoded files work. Convert OpenEXR or XYZE input to RGBE before import.

The importer keeps linear floating-point values above 1 and automatically bakes glossy reflections and diffuse lighting. Assign the texture to a [Skybox](../API/Skybox.md#irradianceintensity) panorama. Raise the irradiance and specular intensities independently. Enable tone mapping on the camera to see detail in highlights.

The project and player store a complete RGBA32F mip chain. The GPU needs filterable RGBA16F support and sufficient memory. A 4096 by 2048 panorama needs about 171 MiB on disk and 85 MiB on the GPU before allocator overhead. Resize the source if its derived texture would reach 2 GiB.

Lightsteam limits individual channels above 65,504 to the GPU maximum and reports how many pixels were affected. The original file stays unchanged. Lower the source exposure and reimport to preserve detail in those highlights. The importer averages the light over each filter sample's area before computing rough reflections and diffuse lighting, so a small bright sun illuminates its surroundings without isolated bright spots.

## References

Drag an asset onto a matching field in the Inspector. A script field of type [Mesh](../API/Mesh.md) takes a mesh inside a model. A [Texture](../API/Texture.md) field takes a texture.

If a reference is missing after you moved a file outside the editor, its `.meta` file probably stayed behind. Move it back beside the asset, or assign the reference again and save the scene.

An exported game contains the assets that its scenes use. If a script finds an asset by ID or name, add that asset to **Additional resources** in [Project Settings](../Editor/Project-Settings.md#build-settings).

[Materials](Materials.md) · [Library](../Editor/Library.md)
