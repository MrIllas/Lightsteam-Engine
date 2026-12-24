# Scene

**View > Scene & Game > Scene** opens an editable view with its own camera. Your toolbar and gizmo preferences are saved per project for your user account. Narrow windows hide the labels first, then move groups into the overflow menu.

## Camera controls

Hold the right mouse button to look around. Use W, A, S and D to fly, E to rise and Q to descend. Left Shift increases speed. Alt and the right mouse button orbit a selection. Drag the middle mouse button to pan. Scroll to move forward or back in perspective, or to zoom in orthographic view.

Press **F** to frame the selection. **G** moves the selected transform to the editor camera, so it changes the scene.

The orientation widget stays in the top right. Click an axis or right-click for a list of views. Drag the center cube to orbit. Click it or the projection label to switch projections. Shift-click the cube to restore a perspective view. The lock prevents rotation while keeping pan, zoom and framing available.

## Transform tools

Drop a [prefab](Prefabs.md) from Library into Scene to place it at its saved transform. To edit its source in isolation, double-click the asset and use **Save** or **Back** in the top toolbar.

Click a visible mesh or component icon to select it. Click empty space to clear the selection. Ctrl-click to add or remove objects. The last selected object supplies the Local handle orientation. The [Hierarchy](Hierarchy.md) also supports range selection.

| Shortcut | Action |
| --- | --- |
| W, E, R | Move, Rotate, Scale |
| Z | Switch Center and Pivot |
| X | Cycle Local, Global and Grid |
| Ctrl during a handle drag | Invert snapping for that drag |
| Escape during a transform drag | Restore the starting transforms |

**Center** uses the combined bounds of the selection including children. Objects without geometry contribute their transform origins. **Pivot** rotates and scales each object around its own origin. Neither changes the mesh pivot. Moving a group preserves its offsets. Local follows the active object, Global follows world axes and Grid follows grid rotation. Scale always uses local axes.

## Grid and snapping

Click the grid to toggle it independently of snapping. Open the arrow beside it to change the plane, cell size, opacity, position or rotation. The grid draws over meshes by default. Turn off **Draw on top of meshes** to let surfaces hide grid lines behind them. **Align to selected** copies the current world pose once. **Reset to world** restores the origin and orientation. Axis-aligned orthographic views temporarily show the corresponding plane unless you set a custom grid rotation.

The three snap buttons toggle Move, Rotate and Scale separately. Their shared arrow opens the values. **Incremental** moves in steps from the starting point. **Absolute** aligns to grid cells. Local movement always uses incremental steps. Rotation uses degrees and scale adds the specified amount. The defaults are 0.25 units, 15 degrees and 0.1 scale.

## Draw modes

The draw mode button at the right end of the toolbar shows the current mode. Both the icon and the arrow open the menu. The [Game view](Game.md) and builds keep their normal materials.

| Mode | Scene appearance |
| --- | --- |
| Shaded | Materials with scene lighting |
| Unlit | White ambient light and no scene lights. Custom lighting and emission can remain visible. |
| Shaded Wireframe | Shaded surfaces with visible triangle edges |
| Wireframe | All triangle edges, including those behind surfaces |

Ember can choose a private draw mode through `scene_camera`. Its clean Scene viewport captures omit editor guides and controls.

## Gizmos

Click **Gizmos** to hide or restore the items in its menu. The grid, orientation widget and transform tools remain available. Click the arrow to change general options or search for a component or script.

- Click an icon in the **Icon** column to toggle its visibility. **3D Icons** scales icons with distance and allows geometry to obscure them. Turn it off for fixed screen sizes. Adjust **Fade Gizmos** to reduce distant clutter.
- For built-in components, choose **Off**, **Selected** or **Always**. To see all box colliders, set **Box Collider** to **Always**. **Mesh Renderer** controls bounding boxes.
- **Selection Outline** highlights selected meshes in orange and descendants in blue. **Selection Wire** shows selected triangle edges. The normals options respect each Mesh Renderer's [Inspector](Inspector.md) setting.
- [Script gizmos](../Scripting/Gizmos.md) can draw editor previews and interactive handles. Disabling a script's Scene gizmos also disables those handles.
