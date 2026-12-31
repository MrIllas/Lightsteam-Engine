# Library

Click **Library** in the bottom bar or choose **Panels > Library** to open it. It shows the Library roots of the project: `Assets`, `Packages` and roots added by modules such as `Evolve Ember`. Move and rename assets here so that references keep working. Most changes need Play to be stopped.

Drag files or folders from Assets to [Vault](Vault.md) to keep a shared copy across projects. Drag Vault assets into a writable Library folder to import copies. For a linked asset, **Open License** in the Inspector reads the original document from Vault. The license stays outside the project.

Models, prefabs, animations, skeletons and materials show a picture with the materials of
your project. The picture changes when you edit the file or a material. Hover over a tile
to play its animation. List rows and **All Assets** show small still pictures.

An animation file without a mesh plays on the closest model in the project with a matching
skeleton. If there is none, you see the bones.

Pictures in a large folder appear a few at a time. During Play, finished pictures stay
visible. New model pictures and hover playback wait until you stop.

Font thumbnails show **Lightsteam** in the grid and **Ls** in the list when the font supports the sample. Select a font to preview custom text and inspect its embedded metadata.

Saved scenes show their active main camera in the grid. Save the scene to update
the picture. Previews render while Play is stopped. See [Vault](Vault.md#scene-thumbnails)
for how screenshots follow shared scene copies.

## Browsing and selection

The folder tree is on the left and the current folder on the right. The arrow goes up one level.
Choose **This Folder** to search its immediate contents. Choose **All Assets** to search names
and paths across readable project, package and module folders. You can also press **F3** and
choose **Search All Assets**.

Try searching for `Stone` and changing **All Types** to **Materials**. Compare the paths in the
results list to tell files with the same name apart. Click **Folder** or right-click a result
and choose **Open Containing Folder**. **Back** or **Alt+Left** returns to the same query,
type filter, selection and scroll position.

| Double-click | Result |
| --- | --- |
| Folder | Opens it |
| Scene | Opens the scene |
| Model | Shows or hides its meshes and animation clips |
| Animation clip or `.lsanim` file | Edits the clip in the [Animation](Animation.md) window |
| Prefab | Edits the [prefab](Prefabs.md#edit-the-source) |
| Script, shader or document | Opens it in the [Code Editor](Code-Editor.md) |

An open model lists its meshes first, as **Mesh 1**, **Mesh 2** and so on when they have no
name. Its clips follow when there is more than one. Hover over a clip to play it. Click it to
select the model. Search finds the model, not the clips inside it.

Click to select, **Ctrl+click** to add or remove one item and **Shift+click** to select a range. Drag from an empty area to select with a box. Hold Shift to add to the selection or Ctrl to toggle it. **Escape** cancels the box.

| Shortcut | Action |
| --- | --- |
| Ctrl+F | Focus the search box in the current search scope. |
| Ctrl+A | Select the files and folders shown by the current search. Expanded meshes and clips belong to their model. |
| Ctrl+2 | Rename a single file or folder. Files keep their extension. |
| Ctrl+D | Duplicate the selection in place with numbered names. Your clipboard stays unchanged. |

With the folder tree focused, **Ctrl+2** and **Ctrl+D** act on the current folder.
Stop Play to rename or duplicate items. Library roots and read-only items are protected.

## Find Usages

Right-click a single asset and choose [Find Usages](Find-Usages.md) to see which objects and
other files refer to it. You can follow a texture to a material and then to a scene object.

## Creating assets

Right-click a folder or an empty area and choose **New**: Folder, Behaviour, [Lighting](Lighting.md), [Post-Processing Profile](Post-Processing.md), [Skybox](Game.md#skyboxes), [Render Texture](Game.md#camera-feeds), Material, Shader, Markdown, Text File or JSON File. The **UI** submenu has the Stylesheet, Theme, Animation and Sprite Atlas of a [game interface](Game-UI.md#style-controls).

To make a prefab, drag an object from the [Hierarchy](Hierarchy.md) into a folder. To bring in files from outside, see [Importing assets](../Assets/Import.md).

**Packages** contains the built-in primitives and [rendering sources](../Assets/Shaders.md#rendering-package). These files are read-only. Right-click a material shader, shared helper or template to create an editable copy in Assets.

## Module roots

An editor module can add its own root folder to the Library. The [Evolve Ember](Evolve-Ember.md) module adds the `Evolve Ember` root. Module roots stay at the top of the tree and you cannot rename, move or delete them.

You can read, create, move and delete items in a folder when its permissions allow it. AI access is separate: folders marked unavailable to AI are hidden from Ember's file listings and Ember cannot read or write them. The `Evolve Ember` root is readable and writable by you only.

## Using assets

Select an asset to see its details in the [Inspector](Inspector.md). Drag a 3D preview to rotate it, scroll to zoom and use **Reset view** to start over. Select several textures or materials to edit common settings. Double-click a file to open its editor where available.

Drag an asset onto a matching field in the Inspector. Drag a model or prefab into [Scene](Scene.md) to place it.

For normal maps and masks, right-click the texture and turn on **Linear data (normal maps, masks)**.

## Moving and copying

Drag items onto a folder in the tree or grid, or onto the up arrow. The label at the cursor names the destination or says why it does not work. Dragging never renames an item.

**Ctrl+X**, **Ctrl+C** and **Ctrl+V** also work. If the name is taken, the pasted item gets a number, such as `Stone 1`.

- **Moving** keeps the ID, so references and unsaved edits are kept. A moved or renamed scene is also updated in Build Settings.
- **Copying** gives new IDs and uses the last saved version. References inside a copy still point to the original assets.
- After copying a script, rename its class. Scripts do not compile while two files define the same class.

## Renaming

Right-click and choose **Rename**. The extension stays the same. Renaming a script file does not rename its class. Use **Scripts > Rename** in the Code Editor for that.

**Show in Explorer** selects the file in Windows. **Copy Path** copies its full path.

## Deleting

Press **Delete** or choose it in the menu. The editor lists what still uses the files and any unsaved changes. Press **Enter** to confirm or **Escape** to cancel.

- Deleting a folder deletes everything in it. Several items are deleted together or not at all.
- **Ctrl+Z** brings them back. Later, use [Pending Deletions](History.md#pending-deletions).
- The list cannot find assets that a script looks up by a name or ID it builds itself.
- If you delete the open scene, it stays open as an unsaved scene.
- A folder that contains a link to another location cannot be deleted.

[Importing assets](../Assets/Import.md) · [Materials](../Assets/Materials.md) · [History](History.md)
