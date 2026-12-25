# Hierarchy

**View > Scene & Game > Hierarchy** shows the scene tree. Select a row to inspect that node. The context menu creates children under the target node.

## Folders and order

Use **Create Folder** to make an editor-only folder or select siblings and press **Ctrl+G**. A folder belongs to a single real parent. It can contain nested folders. Folder membership leaves node IDs, script references, transforms and runtime parenting intact. Use a Spatial Node when nodes should inherit movement.

Each new folder gets a random palette color, favoring colors unused in the scene. Only folder rows have a tinted background. Right-click a folder and choose **Folder Color** to change it. Click the color preview or enter a hex value, then choose **Save Color** to add it to your project palette. Removing a saved color leaves existing folders unchanged. Nested folders keep their own tint and show the outer color at the left edge.

**Delete** on a folder and **Ctrl+Shift+G** dissolve it, leaving the contents in place. **Delete Folder and Contents** removes the whole group. Folder layout saves with the scene or prefab and is excluded from exported game data. Use [History](History.md) to undo scene changes.

Drop between rows to reorder siblings. Drop on a node to change the real parent. Reparenting preserves world pose and refuses cycles or transformations that cannot be represented safely, such as shear. Drop siblings on a folder to organize them.

## Selection and navigation

- **Ctrl+click** toggles a row. **Shift+click** selects a range. Drag from the indentation gutter or blank space to box-select rows. **Ctrl+A** selects visible node rows.
- Selecting a folder selects its contents. The Scene gizmo uses the selection center and moves selected descendants with their parent only once. **F** frames the selection.
- The [Inspector](Inspector.md) shows common components. A dash indicates a mixed value. Editing a shared property applies it across the selection.
- **F2** renames inline. **Ctrl+D** duplicates. **Ctrl+X**, **Ctrl+C** and **Ctrl+V** cut, copy and paste under the target. Duplicates continue numeric suffixes or add a number in parentheses.
- **Ctrl+F** focuses search. Combine a name search with a component filter. Matching branches open temporarily. Use the double arrows to expand or collapse all branches. In narrow panels these commands move into the filter menu.

## Visibility and locking

Hover over the right edge of a row to show its eye and lock controls. Hiding a branch excludes it from Scene rendering and picking. You can still select it here. The Game view and node activation are unchanged. A lock blocks edits in the Hierarchy, Inspector, transform tools and Ember. Unlock at the row where the lock was set. Visibility, locks and expansion state are local preferences.

## Nodes and primitives

**Empty Node** starts without a Transform. Use it for non-spatial groups or scripts that need no position, rotation or scale. It can have children. Transform inheritance stops at this node.

**Spatial Node** starts with a Transform. Use it for a pivot, a movable parent or a position in the scene. Use **Mesh Node** for renderable geometry and **Camera Node** for a game viewpoint. Use **Nodes > Light Node** for a directional, point or spot [light](../API/Light.md). New scenes include a directional light. **Primitives** offers Cube, Cylinder, Ico Sphere, Plane, Quad and UV Sphere with a mesh renderer and a default material.

## Parent and child nodes

Right-click a non-root node and choose **Save as Prefab...** to link a reusable hierarchy. Drag a [prefab](Prefabs.md) from Library onto a parent to create a linked child. The cube icon marks instance roots.

A spatial child inherits its spatial parent's Transform. Moving a parent moves descendants connected through an unbroken chain of Transforms. Use local values when placing a child relative to its parent. Deleting a branch removes its children. The root is protected. Check script references after removing a target.

For example, grouping several meshes under a spatial parent lets you rotate them together. In C# use [GameObject.Parent](../API/GameObject.md#parent) and [Transform](../API/Transform.md).

[Inspector](Inspector.md) · [Scene](Scene.md)
