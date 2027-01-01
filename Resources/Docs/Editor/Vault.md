# Vault

Vault keeps reusable assets in `Documents\Lightsteam\Vault` and shares them across projects.
For files from a conversation, see [Ember's Vault](Ember-Chat.md#embers-vault).

In an open project, choose **Editors > Vault**. Vault opens as a tab beside **Scene Editor**.
Drag the Vault tab down to give it its own window. Drag the window title back to the tabs
to dock it again.

- **Categories** filters the collection across all folders. Choose **All Assets** to clear the filter.
- **Assets** lets you search, sort and select files. The bar below the grid shows counts and progress.
- **Preview** shows the selected asset and its viewing or playback controls.
- **Details** shows the filename, category, properties, tags and available import options.

Drag panel tabs to rearrange them. Use **+** on a panel's tab bar to reopen a panel or move
one there. The last panel stays open.

Without a project, choose **Vault** in the upper-right corner of Project Manager. You can
browse, add, preview and tag assets on a single page. Use the dropdown beside **+** to
choose a category. Choose **Back** to return to the project list.

## Add and find assets

Choose **Add** on the Vault toolbar, or **+** in Project Manager, to pick files or folders.
You can also drop files or folders from Explorer onto Vault or drag them from the project's
[Library](Library.md) into the **Assets** grid. Check the destination and choose **Add to Vault**.
Choose **Open in Explorer** to see the collection on disk. In a narrow editor, open **More**
for this command and the tagging tools.

Vault scans the collection in the background when the editor starts or when you first open
Vault in Project Manager. It watches for changes in Explorer and updates the affected files
and folders. Use **Refresh** for a full scan if an item is missing.

You can browse, search, filter and preview assets as soon as they appear. New results appear in batches below the existing results. During a refresh, Vault keeps the previous results visible until it can confirm which files have disappeared. When indexing finishes, Vault applies the final sort and enables imports and tag edits for the new items.

The bottom bar shows how many files Vault has found while **Scanning**. Once the total is known, **Indexing** shows the number processed and the total for this update. Hover over the ring or count to see the percentage. The count includes license files and ignores folders, the internal cache and any filters you have set. The indicator disappears when the update finishes.

Vault adds files and folders at the root of the collection. When you add a folder, each file
keeps its relative path. Choose **Add > New folder** to create a folder. Right-click an asset
to rename it, move it to a folder or send it to the Recycle Bin. **Move to Recycle Bin** removes
every selected asset and any license file that only those assets use. An animation clip belongs
to its model file and cannot be removed on its own. Changes to originals affect the collection
in every open editor.

Drag the slider below **Assets** all the way left for a list or right for larger thumbnails.
In Project Manager, use **Zoom** in the options menu. Vault and Library remember their
zoom levels separately.

Click to select, **Ctrl+click** to add or remove one item and **Shift+click** to select a range. Drag from an empty area to select with a box. Hold Shift to add to the selection or Ctrl to toggle it. **Escape** cancels the box.

Search ranks matches in paths, categories and tags. Use **Filter** to choose a format, change the sort order or show supported assets only. A warning triangle means the Library cannot import that format. You may still be able to preview it.

## Inspect an asset

Select an asset in **Assets**. Drag with the left mouse button in **Preview** to orbit a model
or pan an image. Scroll over the preview to zoom and double-click to reset the view.

Drag the border of **Preview** to resize the panel. In Project Manager, drag the bottom edge
of a model preview to adjust its height. Use **Floor**, **Grid** and **Skybox** above the
model to switch each one on or off. The editor and Project Manager share these settings
for each Vault.

The floor stays at the starting pose's ground level during playback. Orbit below it to inspect the underside of a model. The floor and grid reappear when you move back above them.

Expand **Details** to see the folder, file size and any available properties such as triangle count or texture dimensions. **Folder** starts at **Vault** and ends at the folder containing the file. In an open project, **Project** shows whether you have imported the asset. Choose **Show in Library** to find the imported copy.

WAV, MP3, FLAC and Ogg Vorbis files have a read-only waveform with playback, seeking, looping and preview volume. Import them into the Library to edit [clip settings](Audio-Mixer.md#clips-and-loops). Other audio and video previews depend on installed Windows codecs.

Vault loads thumbnails as you scroll and keeps recently viewed ones in memory. Switching away from the Vault tab, closing it or choosing **Back** stops playback and releases previews. Ember can still search the catalog. When you return, Vault reloads the preview for your selection and reuses thumbnails saved on disk.

## Models and animation

Vault keeps the source file intact. A model with animation appears in **Models**, and its named clips appear in **Animations**. A motion-only FBX appears in **Animations**. Browse **All Assets** to see each source once, or search for a clip by name. Tags added to a clip belong to that take. A clip also inherits its model's tags.

Hover over a clip to play a small preview. Select it to see the full preview. In **Animation**, click the numbered ruler or drag the orange playhead to pause and inspect a pose. The ruler starts at frame 0. Playback, scrubbing, and frame stepping use the clip’s source rate, including fractional rates such as 29.97 fps. If the file has no usable rate, Vault uses 30 fps. The final tick reaches the exact end of the clip, even when it falls between frames.

Use the arrows beside **Play** to step one frame at a time. The outer buttons jump to the start or end. The frame and time readouts follow the playhead. Adjust the speed or toggle **Loop** to review the motion.

**In place** keeps the character from traveling across the floor. When the rig has a dedicated motion root, it also keeps the starting direction. Jumps and limb movement remain visible. Turn it off to preview the original path and turns. **Skeleton** draws the joints over the character.

The **Preview mesh** list and search show only **Compatible** models whose joint names match the animation. Check the pose because models can have different proportions. Choose **Original mesh** to return to the source model when available, or **Skeleton only** to inspect motion without a mesh.

You can also drop a skinned model onto the picker. Vault can try to retarget a model with similar joint names. If the skeleton is incompatible, the current preview stays in place. Vault remembers the choice for that skeleton. For a motion-only file, Vault first tries a saved character and then nearby models from the pack.

In **Details**, expand **Materials** to switch textures on or off for the whole model or for individual maps. Vault uses embedded images and looks for linked images in the pack. If a link is missing or ambiguous, choose a texture or drop it onto a map. **Restore original** clears a saved assignment. The metallic and roughness channels share one map.

For models with multiple objects, expand **Objects**. Toggle a branch, select **Solo** to isolate it or choose **Show all**. Multiple material slots on one object stay together.

## Scene thumbnails

Add a saved scene from the Library to capture a 384 × 216 preview from its active
main camera. The Vault grid and the selected scene use the same picture. Lightsteam
renders the saved scene while Play is stopped, without opening it or running scripts.
The scene icon remains if the camera is missing or inactive, or the project cannot
resolve required resources.

Vault keeps the screenshot with its thumbnail cache. Replacing the scene in Vault
or changing the saved Vault file refreshes its preview. Editing a separate copy in
a game updates the [Library](Library.md) thumbnail. Add the edited scene back to
Vault and choose **Replace** to update the shared copy.

## Font previews and licenses

Font tiles show **Lightsteam** in each font. List rows show **Ls**. An icon appears if the font cannot display the sample. Use the controls below the sample to try your own text, adjust its size or reset the preview. **Details** shows the family, style and author when available. Expand **Font license** to read any rights information embedded in the font.

When adding a pack, check **License links** before confirming. Vault looks for nearby TXT and Markdown files named LICENSE, LICENCE, OFL or COPYING. It uses the folder and any embedded font copyright to suggest matches. One license can cover several assets. Identical license copies can share a file. Different licenses with the same filename get separate names.

For assets already in Vault, select the files, right-click and choose **License > Link license**. Pick a TXT or Markdown file in Vault or on disk. A file outside Vault is copied into the collection. Use the same menu to relink or unlink a license. The first scan leaves existing assets unlinked.

Select an asset and click **Open License** to read or copy the text. Expand **Referenced by** to find other assets using it. License files stay hidden from asset lists, search and tagging. Other documents appear under **Other**.

Removing the last link or recycling the last linked asset moves the Vault license to the Recycle Bin. If assets disappear outside the editor, Vault asks before removing an unused license. A missing license shows a warning and you can still import the asset.

The project Inspector opens the original through the Vault catalog. Imports and game builds do not include these license files. Keep the Vault available to read them.

## Tag assets

In **Details**, expand **Tags** and click a tag to search for it. Vault derives automatic tags
from filenames and folders. Assigned tags have a highlighted outline. Enter comma-separated
tags and choose **Add** beside the field to assign them to the selection. Use the **×** beside
a tag to remove it from all selected assets. Choose **Rename Tag** on the toolbar to update a
tag throughout the collection.

Choose **Suggest Tags** on the toolbar. In Project Manager, open the options menu for
**Suggest Tags with Ember** and **Rename tag across Vault**.

For suggestions, select a scope and a configured model. Check the scope and provider before
sending. A remote provider receives the eligible content and may charge for each request.
The operation runs separately from chat.

The **Tagging** ring in the bottom bar fills as suggestions arrive. Hover over the ring or label for tagged, failed and skipped counts. Click either to check progress or cancel.

When suggestions are ready, click **Review tags** in the bottom bar. Edit the tags, clear any unwanted selections and choose **Apply selected**. **Hide** keeps the suggestions available for later review. **Dismiss** discards them.

Keep the hidden `.lightsteam` folder with the collection when transferring it to another computer. It holds the catalog, including custom tags, license links and import history.

## Import copies

In an open project, select assets and click **Import** on the Vault toolbar or drag them
to a writable Library folder. Drag to the status bar to open the Library if it is closed.
When you select several assets, the button shows the total selection, for example **Import (3)**.
You need at least one supported asset to start an import.

For one selected model or clip, choose the **Import** mode in **Details** before clicking
**Import** on the toolbar. The available modes depend on the source.

| Mode | Project copy |
| --- | --- |
| **Complete asset** | The source model with its animation and dependencies. Vault bundles external glTF data into the project copy. |
| **Model only** | A GLB with the mesh hierarchy, materials and skinning, without clips. |
| **Visible objects** | A GLB with just the visible objects and their supporting hierarchy. |
| **Selected clip** | One native `.lsanim` file for the active take. |
| **All clips** | A separate `.lsanim` file for each take. |
| **Skeleton only** | A native `.skeleton` file with the bone hierarchy and rest pose. |

Preview mesh choices, playback controls and texture visibility affect only the preview. **Model only** and **Visible objects** include manually assigned texture maps. Use these modes to bring an OBJ into the Library as a GLB.

Check the destination and dependencies. Unsupported formats are skipped. For conflicts, choose Skip, Rename, Reuse identical or Replace where available. To preserve mesh references, import changed models under a new name. Check references after importing bundles, especially for missing textures, ambiguous filenames and dependencies loaded by scripts.

Each imported file belongs to the project. Changing or removing the original leaves the copy intact. A check mark identifies an imported asset. Choose **Show in Library** to locate it. Use **Reimport** to review changes when the source has changed.

Ember can search names and tags, inspect content and copy assets to unused project paths. Configure these actions under [Ember permissions](Ember-Permissions.md). With the default approvals, asking Ember to use Vault assets lets Ember and its workers inspect game assets for that task. Otherwise, Ember asks before sharing content with a model. Ember cannot edit or delete the originals.
