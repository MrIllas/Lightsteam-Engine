# Vault

In Project Manager, select **Vault** in the upper-right corner to browse, add, preview and tag local assets. Choose **Back** to return to the project list.

To import assets into a project, open it and choose **View > Development > Vault** or select the tab beside Scene and Game. Vault shows the local files in `Documents\Lightsteam\Vault` across projects. **Ember's Vault** in [Ember Chat](Ember-Chat.md) holds conversation files for the current project.

## Add and find assets

Select the **+** icon or drop files or folders from Explorer or the project's [Library](Library.md). Check the destination and select **Add to Vault**. Vault scans the collection in the background when the editor starts or when you first open Vault in Project Manager. After that, Vault watches for changes in Explorer and updates the affected files and folders. Use **Refresh** for a full scan if an item is missing.

In **Folders**, click an arrow to expand or collapse a branch. Click a folder name to see its assets and those in its subfolders. **Categories** groups assets by their detected type. The details panel shows this type as read-only. Right-click a file or folder to rename, move or recycle it. Changes to originals affect the collection in every open editor.

Open the window options and drag **Zoom** all the way left for a list. Drag right for larger thumbnails. Vault and Library remember their zoom levels separately.

Use **Ctrl+click** or **Shift+click** for multiple items. Search ranks matches in paths, categories and tags. Use **Filter** to choose a format, change the sort order or show supported assets only. A warning triangle means the Library cannot import that format. You may still be able to preview it.

Drag to orbit a model or pan an image. Scroll over the preview to zoom and double-click to reset. WAV, MP3, FLAC and Ogg Vorbis files have a read-only waveform with playback, seeking, looping and preview volume. Import them into the Library to edit [clip settings](Audio-Mixer.md#clips-and-loops). Other audio and video previews depend on installed Windows codecs.

Vault loads thumbnails as you scroll and keeps recently viewed ones in memory. Switching away from the Vault tab, closing it or choosing **Back** stops playback and releases previews. Ember can still search the catalog. When you return, Vault reloads the preview for your selection and reuses thumbnails saved on disk.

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

Font tiles show **Lightsteam** in each font. List rows show **Ls**. An icon appears if the font cannot display the sample. Select a font to try your own text, adjust its size or reset the preview. The inspector shows any family, style, author and license details embedded in the font.

When adding a pack, check **License links** before confirming. Vault looks for nearby TXT and Markdown files named LICENSE, LICENCE, OFL or COPYING. It uses the folder and any embedded font copyright to suggest matches. One license can cover several assets. Identical license copies can share a file. Different licenses with the same filename get separate names.

For assets already in Vault, select the files, right-click and choose **License > Link license**. Pick a TXT or Markdown file in Vault or on disk. A file outside Vault is copied into the collection. Use the same menu to relink or unlink a license. The first scan leaves existing assets unlinked.

Select an asset and click **Open License** to read or copy the text. Expand **Referenced by** to find other assets using it. License files stay hidden from asset lists, search and tagging. Other documents appear under **Other**.

Removing the last link or recycling the last linked asset moves the Vault license to the Recycle Bin. If assets disappear outside the editor, Vault asks before removing an unused license. A missing license shows a warning and you can still import the asset.

The project Inspector opens the original through the Vault catalog. Imports and game builds do not include these license files. Keep the Vault available to read them.

## Tag assets

Vault derives automatic tags from filenames and folders. Enter comma-separated tags and choose **Add** to assign them to the selection. Use the small **x** beside a tag to remove it. Choose **Rename tag across Vault** from the window options to update a tag throughout the collection.

Choose **Suggest Tags with Ember** from the window options. Select a scope and a configured model. Review which files the model can inspect before sending. A remote provider receives the eligible content and may charge for each request. The operation runs separately from chat.

The ring in the toolbar fills as suggestions arrive. Hover for tagged, failed and skipped counts. Click to check progress or cancel. Review and edit the returned tags, clear any unwanted selections, then choose **Apply selected**. Dismiss discards suggestions.

Keep the hidden `.lightsteam` folder with the collection when transferring it to another computer. It holds the catalog, including custom tags, license links and import history.

## Import copies

Select assets and click the **Import to Library** icon, drag to a writable Library folder or right-click a Vault folder. Check the destination and dependencies. Unsupported formats are skipped. For conflicts, choose Skip, Rename, Reuse identical or Replace where available. To preserve mesh references, import changed models under a new name. Check references after importing bundles, especially for missing textures, ambiguous filenames and dependencies loaded by scripts.

Each imported file belongs to the project. Changing or removing the original leaves the copy intact. A check mark identifies an imported asset. Choose **Show in Library** to locate it. Use **Reimport** to review changes when the source has changed.

Ember can search names and tags, inspect content and copy assets to unused project paths. Configure these actions under [Ember permissions](Ember-Permissions.md). With the default approvals, asking Ember to use Vault assets lets Ember and its workers inspect game assets for that task. Otherwise, Ember asks before sharing content with a model. Ember cannot edit or delete the originals.
