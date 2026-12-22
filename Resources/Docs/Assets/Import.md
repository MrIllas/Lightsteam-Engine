# Importing assets

Drop supported files into the editor or place source files under `Assets`. The [Library](../Editor/Library.md) shows the imported items. Preserve the metadata beside each source when backing up the project.

## Supported files

| Type | File extensions for drag and drop | Use |
| --- | --- | --- |
| Models | .fbx | Hierarchies and individual meshes |
| Textures | .png, .dds | Material samplers and script references |
| Source | .cs, .shader, .lss | Gameplay and rendering |
| Documents | .md, .markdown, .txt, .json | Notes, previews and data |

Convert JPEG images to PNG before dropping them. File scanning and drag and drop have different format checks. An imported FBX model supplies geometry. Its presence does not provide a C# animation player.

## Models and references

Expand a model in the Library to choose one of its meshes. Assign a compatible asset to a component by dragging it into the Inspector. A script field typed as [Mesh](../API/Mesh.md) expects a mesh subasset. A [Texture](../API/Texture.md) field accepts a texture asset.

A missing reference after a manual move can mean that the metadata was left behind. Restore the matching metadata or reassign the reference and save the scene. When a script looks up an asset by a computed ID, include it under **Additional resources** in [Project Settings](../Editor/Project-Settings.md).
