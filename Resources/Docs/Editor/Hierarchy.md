# Hierarchy

**View > Scene & Game > Hierarchy** shows the objects of the scene as a tree. Select a row to edit the object in the [Inspector](Inspector.md). Right-click a row for the menu.

## Nodes and primitives

**Create** adds an empty kind of object below the one you clicked:

| Entry | Use it for |
| --- | --- |
| **Empty Node** | Groups and scripts that need no position. It has no Transform. |
| **Spatial Node** | A pivot, a position or a parent that moves its children. |
| **Mesh Node** | Geometry that you assign yourself. |
| **Camera Node** | A viewpoint for the game. |
| **Light Node** | A directional, point or spot [light](../API/Light.md). |
| **UI** | A Canvas, text, button or another part of a [game interface](Game-UI.md). |

**Primitives** adds a Cube, Cylinder, Ico Sphere, Plane, Quad or UV Sphere with a mesh, a material and a fitting [collider](Inspector.md#colliders).

## Parent and child nodes

Drop an object on another one to make it a child. Drop it between rows to change the order. A child moves, turns and scales with its parent. Deleting an object deletes its children.

- The object keeps its place in the world when you change its parent. A move that would need a skewed shape is refused.
- An Empty Node breaks the chain. Its children do not follow the objects above it.
- The root is the scene itself. It cannot be deleted. Select it to change the [ambient light](../API/RenderSettings.md).

To reuse an object with its children, save it as a [prefab](Prefabs.md). A cube icon marks prefab instances.

## Keyboard shortcuts

| Shortcut | Action |
| --- | --- |
| Ctrl+click, Shift+click | Add one row, select a range |
| Ctrl+A | Select all visible rows. During Play, clear the filter to include collapsed descendants for [Keep on Stop](Inspector.md#keep-on-stop). |
| Ctrl+F | Search. Combine it with the component filter. |
| F | Frame the selection in [Scene](Scene.md) |
| F2 | Rename |
| Ctrl+D | Duplicate. The copy gets the next number. |
| Ctrl+X, Ctrl+C, Ctrl+V | Cut, copy, paste below the selected object |
| Ctrl+G, Ctrl+Shift+G | Group objects in a folder, dissolve a folder |
| Delete | Delete the selection |

Drag from an empty area to select rows with a box. The double arrows expand or collapse the whole tree. In a narrow panel they are in the filter menu.

## Folders and order

A folder keeps the list tidy and has no effect on the game. It does not change parents, positions or script references. Use a Spatial Node instead when objects should move together.

- Choose **Create Folder**, or select objects with the same parent and press **Ctrl+G**. Folders can be nested.
- Selecting a folder selects its contents.
- **Delete** on a folder removes only the folder. **Delete Folder and Contents** removes everything.
- **Folder Color** changes the tint of the folder. **Save Color** adds the color to the palette of the project.

Folders are saved with the scene or prefab and left out of exported games.

## Visibility and locking

Point at the right edge of a row to see two controls. They are your own preferences and do not affect the game.

- The **eye** hides the object and its children in Scene. You can still select them here.
- The **lock** prevents changes in the Hierarchy, the Inspector, the transform tools and Ember. Unlock at the row where the lock was set.

[Inspector](Inspector.md) · [Scene](Scene.md) · [GameObject](../API/GameObject.md)
