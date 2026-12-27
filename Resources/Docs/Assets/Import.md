# Importing assets

Drop files from Windows Explorer onto the editor to copy them into the folder that is open in [Library](../Editor/Library.md). You can also place files in `Assets` yourself. The editor imports them and shows the result in the Library.

## Supported file formats

| Type | Drop onto the editor | Also imported from `Assets` |
| --- | --- | --- |
| Models | `.fbx`, `.dae`, `.glb`, `.gltf` | |
| Animation data | `.animation`, `.animator`, `.skeleton`, `.bonemask`, `.retarget`, `.motion`, `.timeline` | |
| Textures | `.png`, `.dds` | `.tga` |
| [Audio](../Editor/Audio-Mixer.md) | .wav, .mp3, .flac, .ogg (Vorbis), .playlist | |
| Fonts | | `.ttf`, `.otf` |
| Scripts and shaders | `.cs`, `.shader`, `.lss` | |
| Documents | `.md`, `.markdown`, `.txt`, `.json` | |

- JPEG (`.jpg`) is not supported. Convert the image to PNG.
- For a multi-file glTF, copy the folder into `Assets` with its relative buffers intact. Dropping a single file copies only that file.
- Export glTF without Draco, Meshopt or quantized geometry. The importer names the extension when a file needs one it cannot read.
- Models with a rig or animation clips create an [Animator](../Editor/Animator.md) on the root. Mesh children use the shared skeleton. Choose [Animation](../Editor/Animation.md) to inspect the clips.
- A document is not copied when a file with the same name already exists.

Each imported file gets a `.meta` file with its ID. Keep the two together.

## Model size

One unit is one metre. The importer reads the unit stored in the file and converts the model. A cube modeled as 100 centimetres is one metre wide in the scene. If a model is too big or too small, often by 100 times, correct the unit or scale in the export settings of your modeling tool and import it again.

## Using models

Double-click a model in the Library to show its meshes. Drag the model into [Scene](../Editor/Scene.md) to place all of it. For static FBX and DAE files the nodes become game objects. A node with several meshes gets one child per mesh.

The importer also looks for a material for each mesh. It uses the file name of the diffuse texture in the model:

1. If `Assets` has a material with that name, the mesh uses it.
2. Otherwise, if `Assets` has a texture with that name, the importer creates a material beside it.
3. Otherwise the mesh uses the default material.

Import the textures before the model to get textured materials at once. Two textures with the same name in different folders are an error, because the importer cannot choose.

## Textures

A color texture is read as sRGB. For normal maps, masks and other data, right-click the texture in the Library and turn on **Linear data (normal maps, masks)**.

## References

Drag an asset onto a matching field in the Inspector. A script field of type [Mesh](../API/Mesh.md) takes a mesh inside a model. A [Texture](../API/Texture.md) field takes a texture.

If a reference is missing after you moved a file outside the editor, its `.meta` file probably stayed behind. Move it back beside the asset, or assign the reference again and save the scene.

An exported game contains the assets that its scenes use. If a script finds an asset by ID or name, add that asset to **Additional resources** in [Project Settings](../Editor/Project-Settings.md#build-settings).

[Materials](Materials.md) · [Library](../Editor/Library.md)
