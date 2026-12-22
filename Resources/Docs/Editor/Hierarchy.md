# Hierarchy

**View > Scene & Game > Hierarchy** shows the scene tree. Select a row to inspect that object. The context menu creates children under the target node.

## Nodes and primitives

**Empty Node** is a grouping object without a spatial transform. **Spatial Node** has a transform. Use **Mesh Node** for renderable geometry and **Camera Node** for a game viewpoint. **Primitives** offers Cube, Cylinder, Ico Sphere, Plane, Quad and UV Sphere with mesh and material components.

## Parent and child objects

Right-click a non-root object and choose **Save as Prefab...** to link a reusable hierarchy. Drag a [prefab](Prefabs.md) from Library onto a parent to create a linked child. The cube icon marks instance roots.

A child's world pose includes its parent's transform. Moving a parent moves its descendants. Use local values when placing a child relative to its parent. Deleting a branch removes its children. The root is protected. Check script references after removing a target.

For example, grouping several meshes under a spatial parent lets you rotate them together. In C# use [GameObject.Parent](../API/GameObject.md#parent) and [Transform](../API/Transform.md).

[Inspector](Inspector.md) · [Scene](Scene.md)
