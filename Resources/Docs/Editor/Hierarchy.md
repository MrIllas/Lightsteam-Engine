# Hierarchy

**Panels > Hierarchy** opens the full scene tree with editor folders. You can keep it open
alongside [Find](Scene.md#find-nodes). Both follow the same selection and keep separate searches.
Select a row to edit the node in the [Inspector](Inspector.md). Right-click a row for the menu.

## Nodes and primitives

Right-click a node and choose **New** to add a child.

| Entry | Use it for |
| --- | --- |
| **Empty Node** | Groups and scripts that need no position. It has no Transform. |
| **Spatial Node** | A pivot, a position or a parent that moves its children. |
| **Audio** | An [Audio Listener, Audio Source or Music Player](Audio-Mixer.md). |
| **Light Node** | A directional, point or spot [light](../API/Light.md). |
| **Primitives** | A Cube, Cylinder, Ico Sphere, Plane, Quad or UV Sphere with a mesh, a material and a fitting [collider](Inspector.md#colliders). |
| **UI** | A Canvas, text, button or another part of a [game interface](Game-UI.md). |
| **Camera Node** | A viewpoint for the game. |
| **Ember** | The [animated Ember character](Animation.md). |
| **Mesh Node** | Geometry that you assign yourself. |

## Parent and child nodes

Drop an object on another one to make it a child. Drop it between rows to change the order. A child moves, turns and scales with its parent. Deleting an object deletes its children.

- The object keeps its place in the world when you change its parent. A move that would need a skewed shape is refused.
- An Empty Node breaks the chain. Its children do not follow the objects above it.
- The root is the scene itself. It cannot be deleted. Select it to change the [ambient light](../API/RenderSettings.md).

To reuse an object with its children, save it as a [prefab](Prefabs.md). A cube icon marks prefab instances.

## Find objects by component or script

Open **Filter** next to the search box. Type `AudioSource` to find objects with an audio
source, or choose an attached C# class such as `PlayerMove` under **Script classes**.
The class filter includes disabled instances. Choose **Script** to see all scripted objects.
You can also choose a specific collider or joint type, such as **BoxCollider** or **HingeJoint**.

Leave the main search box empty to match any object name. Type there to narrow the results
by name. Press **Ctrl+A** with the Hierarchy focused to select just the matches. **Clear**
removes the type filter and keeps the name search.

## Keyboard shortcuts

| Shortcut | Action |
| --- | --- |
| Ctrl+click, Shift+click | Add one row, select a range |
| Ctrl+A | Select visible objects. With a search or component filter, select only matches. Parents shown for context stay unselected. During Play, clear the filter to include collapsed descendants for [Keep on Stop](Inspector.md#keep-on-stop). |
| Ctrl+F | Search. Combine it with the component filter. |
| F | Frame the selection in [Scene](Scene.md) |
| Ctrl+2 | Rename a node or folder |
| Ctrl+D | Duplicate. The copy gets the next number. |
| Ctrl+X, Ctrl+C, Ctrl+V | Cut, copy, paste below the selected object |
| Ctrl+G, Ctrl+Shift+G | Group objects in a folder, dissolve a folder |
| Delete | Delete the selection |

Drag from an empty area to select rows with a box. While filtering, box and range selections
also skip parents shown only for context. You can still click a parent directly.
The double arrows expand or collapse the whole tree. In a narrow panel they are in the filter menu.

## Folders and order

A folder keeps the list tidy and has no effect on the game. It does not change parents, positions or script references. Use a Spatial Node instead when objects should move together.

- Choose **Create Folder**, or select objects with the same parent and press **Ctrl+G**. Folders can be nested.
- Selecting a folder selects its contents.
- **Delete** on a folder removes only the folder. **Delete Folder and Contents** removes everything.
- **Folder Color** changes the tint of the folder and the rows inside it. The color stays visible on hovered and selected rows. **Save Color** adds the color to the palette of the project.

Folders are saved with the scene or prefab and left out of exported games.

## Visibility and locking

Point at the right edge of a row to see two controls. They are your own preferences and do not affect the game.

- The **eye** hides the object and its children in Scene. You can still select them here.
- The **lock** prevents changes in the Hierarchy, the Inspector, the transform tools and Ember. Unlock at the row where the lock was set.

[Inspector](Inspector.md) · [Scene](Scene.md) · [GameObject](../API/GameObject.md)
