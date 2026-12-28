# Importing assets

Drop files from Windows Explorer onto the editor to copy them into the folder that is open in [Library](../Editor/Library.md). You can also place files in `Assets` yourself. The editor imports them and shows the result in the Library.

If a name is taken, the editor asks before changing anything. Choose for each conflict.

- **Skip** or **Escape** leaves the existing file alone.
- **Keep Both** imports a numbered copy with a new ID, such as `Stone 1.png`.
- **Replace** updates the existing file and keeps its ID. Objects using that asset see
  the change. Save or discard unsaved edits to the file first.

Stop Play and finish prefab editing to replace a file. For models, a folder with the same
name or a name reserved by a leftover `.meta` file, choose **Keep Both** or **Skip**.

## Supported file formats

| Type | Drop onto the editor | Also imported from `Assets` |
| --- | --- | --- |
| Models | `.fbx`, `.dae`, `.glb`, `.gltf` | |
| Animation data | `.animation`, `.animator`, `.skeleton`, `.bonemask`, `.retarget`, `.motion`, `.timeline` | |
| Textures | `.png`, `.dds`, `.hdr` | `.tga` |
| [Audio](../Editor/Audio-Mixer.md) | .wav, .mp3, .flac, .ogg (Vorbis), .playlist | |
| Fonts | | `.ttf`, `.otf` |
| Scripts and shaders | `.cs`, `.shader`, `.lss` | |
| Documents | `.md`, `.markdown`, `.txt`, `.json` | |

- JPEG (`.jpg`) is not supported. Convert the image to PNG.
- For a multi-file glTF, copy the folder into `Assets` with its relative buffers intact. Dropping a single file copies only that file.
- Export glTF without Draco, Meshopt or quantized geometry. The importer names the extension when a file needs one it cannot read.
- Use PNG or JPEG textures in glTF. A file that requires WebP or KTX2 does not import. When the extension is optional and has no PNG or JPEG fallback, the model imports without that texture and the Console names the map.
- Models with a rig or animation clips create an [Animator](../Editor/Animator.md) on the root. Mesh children use the shared skeleton. Choose [Animation](../Editor/Animation.md) to inspect the clips.

Each imported file gets a `.meta` file with its ID. Keep the two together.

## Model size

One unit is one metre. The importer reads the unit stored in the file and converts the model. A cube modeled as 100 centimetres is one metre wide in the scene. If a model is too big or too small, often by 100 times, correct the unit or scale in the export settings of your modeling tool and import it again.

## Using models

Double-click a model in the Library to show its meshes. Drag the model into [Scene](../Editor/Scene.md) to place all of it. For static FBX and DAE files the nodes become game objects. A node with several meshes gets one child per mesh.

To use a simpler version of a static mesh at a distance, expand **Level of detail** on the [Mesh Renderer](../API/MeshRenderer.md#setlods). Assign a second mesh and the height on screen at which it should replace the original. Use matching pivots, scale and material UVs.

## Model materials

A new glTF or GLB import creates editable [materials](Materials.md) and extracts texture images. A simple base color uses Lightsteam/Lit. An authored metallic or roughness value, a packed metallic and roughness map, normal map, occlusion, emission, alpha mask, UV1 or texture transform selects [Lightsteam/PBR](Materials.md#metallic-and-roughness). A material explicitly marked unlit uses Lightsteam/Unlit.

- PBR supports two UV sets, vertex color, tangent-space normal maps and per-map scale, offset and rotation. Export tangents with the model or let the importer generate them from the normal map's UV set.
- Alpha masks use `cutoff`. Blended materials use alpha blending with depth writes off. Double-sided surfaces disable back-face culling.
- Use repeat wrapping. The importer warns and uses repeat if a map requests another wrap mode. Keep advanced maps and transforms on PBR surfaces.

For FBX and DAE, place referenced images in `Assets` before importing the model. The importer resolves external images by file name. Keep names unique across folders. Check the Console for unresolved textures and enable **Normal map** on existing normal textures and **Linear data** on existing occlusion maps.

### Reimport materials

After changing material values in the source model, select it in the Library and choose **Reimport materials**. Lightsteam updates imported values that still match the previous import. It preserves edited and removed properties, assigned textures and custom shader choices. This command keeps the original meshes and material links.

Keep the model and material `.meta` files. Older imports without recorded defaults, missing links and read-only materials are skipped. Edit these materials by hand or import a new copy of the model.

## Textures

Select a texture in the Library and change its import settings in the Inspector.

| Setting | When to use it |
| --- | --- |
| **Normal map** | Decode tangent-space normals as linear data and normalize them at every mip level. |
| **Alpha cutoff** | Enter a value from 0 to 1 that matches the cutout material. The importer adjusts mip alpha to keep nearby and distant foliage coverage as similar as the lower resolution allows. Use 0 to disable. |
| **Linear data** | Enable for metallic and roughness maps, occlusion and masks. Leave off for sRGB color, albedo and emission. |
| **Point filter** | Enable to keep individual texels sharp for pixel art. |
| **Mipmaps** | Smaller copies of the texture reduce shimmer at a distance. Disable for unpadded atlases that bleed at their edges. New ordinary textures enable mipmaps by default. Existing assets without this setting keep them off. |
| **Compression** | Opt in to BC1 for opaque color or BC3 for textures with alpha. Keep it off for exact colors, pixel art and precision masks. Normal maps and lighting panoramas stay uncompressed. Devices without compatible BC sampling expand the baked mip levels to RGBA8. |
| **Environment** | Use a 2:1 sRGB panorama for [Skybox lighting](../API/Skybox.md#irradianceintensity). The importer filters reflections by roughness and bakes diffuse lighting into the smaller mip levels. This mode controls color space, filtering and mipmaps together. |

The glTF importer sets **Normal map** and **Alpha cutoff** for extracted normal and masked base-color textures. If a material uses a different threshold after editing, update the texture cutoff to match.

The editor stores ordinary color and data textures as uncompressed 8-bit RGBA. Large textures can increase build size and video memory use. Resize the source image if a smaller one gives the same result in the game.

### HDR panoramas

For a bright sky or studio light source, use a 2:1 equirectangular Radiance `.hdr` file. Choose RGBE encoding with horizontal scanlines. Both flat and run-length encoded files work. Convert OpenEXR or XYZE input to RGBE before import.

The importer keeps linear floating-point values above 1 and automatically bakes glossy reflections and diffuse lighting. Assign the texture to a [Skybox](../API/Skybox.md#irradianceintensity) panorama. Raise the irradiance and specular intensities independently. Enable tone mapping on the camera to see detail in highlights.

The project and player store a complete RGBA32F mip chain. The GPU needs filterable RGBA16F support and sufficient memory. A 4096 by 2048 panorama needs about 171 MiB on disk and 85 MiB on the GPU before allocator overhead. Lower the source exposure for values above 65,504, or resize the source if its derived texture would reach 2 GiB.

## References

Drag an asset onto a matching field in the Inspector. A script field of type [Mesh](../API/Mesh.md) takes a mesh inside a model. A [Texture](../API/Texture.md) field takes a texture.

If a reference is missing after you moved a file outside the editor, its `.meta` file probably stayed behind. Move it back beside the asset, or assign the reference again and save the scene.

An exported game contains the assets that its scenes use. If a script finds an asset by ID or name, add that asset to **Additional resources** in [Project Settings](../Editor/Project-Settings.md#build-settings).

[Materials](Materials.md) · [Library](../Editor/Library.md)
