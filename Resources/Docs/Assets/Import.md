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

## Model size

One unit is one metre. The importer reads the unit that an FBX file declares and converts the model to metres. A cube modeled as 100 centimetres is one metre wide in the scene. If a model appears 100 times too large or too small, correct the unit or scale in the export settings of your modeling tool. Models imported by an earlier version keep their size until they are imported again.

## Models and references

Expand a model in the Library to choose one of its meshes. Assign a compatible asset to a component by dragging it into the Inspector. A script field typed as [Mesh](../API/Mesh.md) expects a mesh subasset. A [Texture](../API/Texture.md) field accepts a texture asset.

A missing reference after a manual move can mean that the metadata was left behind. Restore the matching metadata or reassign the reference and save the scene. When a script looks up an asset by a computed ID, include it under **Additional resources** in [Project Settings](../Editor/Project-Settings.md).
