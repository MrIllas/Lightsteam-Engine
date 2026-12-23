# Library

**View > Development > Library** browses the project's Assets tree. It connects source files with the imported resources used by scenes.

Delete files and folders here and review what references them first. Use [History](History.md#pending-deletions) to restore them or permanently remove them.

## Browsing and selection

Click a folder in the tree or double-click its tile to open it. Use the arrow to go up one level. Search filters the current folder. Double-click a model to show or hide its meshes. Double-click a `.sc` file to open the scene. Moving or renaming a scene or its parent folder here updates the open scene path and Build Settings, including disabled scenes.

Click a tile to select it. **Shift-click** adds the range from the last individually clicked tile. **Ctrl-click** toggles one tile. Click empty space to clear the selection.

Drag from empty space to select every tile the rectangle touches. Hold **Shift** to add to the selection or **Ctrl** to toggle tiles. Move near the top or bottom edge to scroll. **Escape** restores the previous selection. In list view, the space to the right of a name also starts a selection.

## Moving and copying

Drag files or folders onto a folder in the tree or grid to move them. Drop them on the up arrow to move them to the parent folder. Hold the drag over a closed tree folder to open it, or near an edge to scroll. The label beside the cursor names the destination or explains why the items cannot go there. Drag a single asset to assign it to a compatible component.

Press **Ctrl+X** to cut or **Ctrl+C** to copy, open another folder and press **Ctrl+V**. To paste into a folder without opening it, right-click it and choose **Paste**. In the folder tree, the shortcuts use the current folder. Cut items stay in place and look faded until you paste. **Escape** cancels the cut. Copied items can be pasted several times. **Ctrl+Z** undoes a paste in one step.

If the name is already in use, a pasted item receives a number, such as `Stone 1`. Dragging never renames an item and refuses the move instead.

Moving keeps asset IDs, so references still work, and keeps unsaved edits. A copy uses the last saved version and receives new IDs. References inside a copy still point to the original assets. After copying a script, rename its class. Scripts cannot compile while two files define the same class.

The Assets root and Packages cannot be cut or copied. Stop Play first.

## File operations

Drag an object from Hierarchy into a folder under Assets to save a [prefab](Prefabs.md). Double-click a prefab to edit its source in isolation. Drag it into Scene or Hierarchy to place a linked instance.

Right-click a file or folder and choose **Rename** to change its name in place. Extensions stay unchanged. Stop Play first. The Library keeps asset IDs and rejects conflicting names and moves into descendants. The Assets root stays fixed.

Right-click a folder or empty space in the Library and choose **New** to create a folder, behaviour, material or shader. A folder menu creates the item inside that folder. Empty space uses the folder currently on screen.

**Show in Explorer** selects a file or folder in its parent directory. On empty space it opens the current directory. **Copy Path** copies the corresponding absolute Windows path.

## Deleting

Press **Del** or right-click and choose **Delete** to remove everything selected in the grid. In the folder tree, **Del** removes the current folder and the menu removes the folder you clicked. Deleting a folder removes everything inside it. The Assets root and Packages cannot be deleted. Stop Play first.

Review the affected references, then press **Enter** or choose **Delete**. **Escape** cancels. Several items are deleted together or not at all. **Ctrl+Z** restores them in one step.

Unsaved documents are listed before you confirm. Only undo restores their unsaved changes. If you delete the open scene, it stays open as an unsaved scene. A folder that contains a link to another location cannot be deleted.

## Documents

**New** also offers Markdown, plain text and JSON. Double-click a document to open it in [Code Editor](Code-Editor.md). Project documents stay separate from the bundled manual. A Markdown page in Assets is never automatically added to Docs.

[Import formats](../Assets/Import.md) · [Materials](../Assets/Materials.md)
