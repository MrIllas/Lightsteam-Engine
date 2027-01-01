# Scene Editor

The Scene Editor is where you place and move nodes. It has its own camera, separate from the game. During Play, press **F8** to inspect the live Scene or return to the Game.

## Scene toolbar

The icons at the top left of the Scene switch to **2D / Rect**, choose a draw mode, toggle [post-processing effects](Post-Processing.md#choose-what-the-scene-view-shows), show the grid or gizmos, and preview audio. Hover over an icon for a tooltip. On the right, choose Move, Rotate or Scale, set the handle position and orientation, and adjust snapping.

In **2D / Rect**, use **Snap** and **Isolate** for the [Canvas](Game-UI.md). Click the cube icon at the top left to return to 3D.

When space is tight, open **More Scene tools** for any controls that no longer fit. The editor remembers your transform, snapping and gizmo settings for each project.

## Find nodes

With the Scene focused, press **/** or the **backtick** key. You can also open **Find** from the
path at the top center or the top of the **Space** wheel. This works in 3D, **2D / Rect** and the live Scene.

- Clear the selection to search the whole scene. Select a node to search its branch, including nested children.
  For multiple selections, Find starts at their nearest shared parent.
- Click an arrow to expand a branch. Click a node to select it and double-click
  it to enter. Click an ancestor in the path to move up.
  The number beside a node counts its direct children.
- Type a name or filter by component or script. **Spatial** shows nodes with a 3D Transform.
  **Non-spatial** includes logic nodes and UI elements with only a RectTransform. Click the active filter to clear it.
- **Ctrl+click** toggles a node and **Shift+click** selects a range. Selected nodes outside the results
  appear at the end with a faint parent path. **Delete** and **Ctrl+D** act on the whole selection.
- Right-click a node to add a child. Drag onto a node or an ancestor in the path to change parents.
  Drop between rows to reorder siblings. Use the [Hierarchy](Hierarchy.md) for editor folders.

| Key | Action |
| --- | --- |
| Up, Down | Browse results |
| Right, Left | Expand or collapse a branch |
| Enter | Select and enter the highlighted node |
| Backspace | Return to the previous level when the query is empty |
| Ctrl+2 | Rename a node |
| F | Frame a node while browsing. An Empty Node frames its spatial descendants if it has any. |
| Escape | Cancel an edit, clear a filter or close Find |

## Saving

Press **Ctrl+S** in Scene, Hierarchy or Inspector to save the scene. The first save of an
untitled scene asks for a filename. While [editing a prefab](Prefabs.md#edit-the-source),
the same shortcut saves the prefab. In [Code Editor](Code-Editor.md) it saves the active tab.

## Camera shortcuts

These keyboard and mouse shortcuts move the Scene camera.

| Input | Action |
| --- | --- |
| Hold right mouse button | Look around |
| … with W, A, S, D (WASD) | Fly |
| … with E, Q | Rise, descend |
| … with the mouse wheel | Scroll up to fly faster or down to fly slower |
| … with Shift | Double your speed while held |
| Alt + right mouse button | Orbit the selection |
| Middle mouse button | Pan |
| Wheel | Zoom |
| F | Frame the selection |
| G | Match the selected object's world position and rotation to the Scene camera, even under a transformed parent. The object's local scale stays the same. |

The Scene camera starts at 6 units per second. When you adjust the fly speed, the viewport briefly shows the new speed. The editor remembers it separately for each project.

The navigation cube stays visible in the top right of the Scene and shows which way the camera faces. Click an axis to look along it, drag the cube to orbit, or right-click it for a list of views. Click the cube or its label to switch between perspective and orthographic. Shift+click restores a three-quarter view. The lock stops rotation and keeps pan, zoom and framing.

## Transform tools

Click a mesh or icon to select it. **Ctrl+click** adds or removes one object. Click an empty
area to clear the selection.

Drag with the left mouse button to draw a selection box. Release to select visible parts of
meshes and icons inside the box. **Shift+drag** adds to the selection and **Ctrl+drag** toggles
each object once. **Escape** cancels the drag. The box skips hidden and locked objects.
Start away from transform handles, the navigation cube and the camera preview.

Mesh selection tests the clicked pixel or the pixels in the box against visible geometry.
Surface shaders reuse their vertex movement and cutouts. A custom shader without a selection
pass uses the original mesh. Results arrive after the GPU finishes the frame. A newer click
or a scene change cancels a pending selection.

Drag a model, primitive or [prefab](Prefabs.md) from the Library into Scene. The marker shows
the contact point and its world coordinates. **Surface** places the object against a mesh.
On empty space, **Grid** uses the current grid plane. **Free** places it along the viewing
ray when the ray misses the grid. Press **Escape** before releasing to cancel, or **Ctrl+Z**
after placing to undo the drop.

Select a camera and click **Pin** above its preview to keep the shot visible as you move
other objects. **Unpin** follows the selection again. Removing that camera or changing scenes
clears the pin. See [Game cameras](Game.md#cameras) for more about the preview.

| Keyboard shortcut | Action |
| --- | --- |
| W, E, R | Move, Rotate, Scale |
| Z | Switch Center and Pivot |
| X | Cycle Local, Global and Grid |
| Ctrl while dragging a handle | Turn snapping on or off for that drag |
| Escape while dragging | Put the objects back |

- **Center** uses the middle of the whole selection. **Pivot** turns and scales each object around its own origin.
- **Local** follows the axes of the last selected object, **Global** the world and **Grid** the grid. Scale always uses local axes.

## Grid and snapping

The grid button shows or hides the grid. Its arrow opens the plane, cell size, opacity, position and rotation. **Align to selected** copies the pose of the selected object once. **Reset to world** goes back to the origin.

By default, grid lines stay visible on surfaces that lie in the grid plane. Closer meshes hide the lines. Turn on **Draw on top of meshes** to see the grid through meshes.

The three snapping buttons show the step for Move, Rotate and Scale when space allows. Click a button to toggle snapping. Click the arrow beside them or press **F3** and search for **Snap Settings** to change the steps. The defaults are 0.25 units, 15 degrees and 0.1. **Incremental** moves in steps from where the object is. **Absolute** moves to grid cells. Local movement always uses steps.

## Draw modes

Open the draw mode on the left of the toolbar to change how the Scene looks. It starts at **Shaded**. [Game](Game.md) and exported games are not affected.

| Mode | Appearance |
| --- | --- |
| Shaded | Materials with the lights of the scene |
| Unlit | White ambient light without lamps. Emission stays visible. |
| Shaded Wireframe | Shaded surfaces with triangle edges |
| Wireframe | All triangle edges, including those behind surfaces |

## Gizmos

Gizmos are the icons, outlines and lines that show what you cannot see in the game. The **Gizmos** button hides them all. The grid, the cube and the transform tools stay. Its arrow opens the options:

- **3D Icons** makes icons smaller with distance and lets objects cover them. Turn it off for a fixed size. **Fade Gizmos** fades out icons and gizmos that are small on screen. Its slider sets the size where fading starts.
- **Spatial icons** controls the hollow circle for a spatial node without a usable mesh or type icon.
  Each node shows at most one icon. Point, spot and area lights use a bulb. Directional lights use a sun.
  Click a numbered group of overlapping icons to choose a node.
- **Selection Outline** draws an orange line around the selection and a blue one around its children. **Selection Wire** shows its triangles.
- **Vertex Normals** and **Face Normals** apply to renderers that show normals in the [Inspector](Inspector.md).
- The table sets an **Icon** and a **Gizmo** for each component: **Off**, **Selected** or **Always**. For example, set Box Collider to Always to see every box. Cameras start on **Always** and show their whole view, from the near to the far plane. Gizmos of nodes you have not selected are dimmer.
- **Scripts** turns the [gizmos of your scripts](../Scripting/Gizmos.md) on or off.

## Debug geometry

**Debug Lines and Rays**, in the same menu, shows what scripts draw with [Debug.DrawLine](../API/Debug.md#drawline) and [Debug.DrawRay](../API/Debug.md#drawray) during Play. Select an object to see the shapes of its colliders, character controller and joints.

[Hierarchy](Hierarchy.md) · [Inspector](Inspector.md)
