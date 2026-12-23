# Scene

**View > Scene & Game > Scene** shows an editable view of your scene. Its navigation camera is independent of the [Game camera](Game.md).

## Camera controls

Hold the right mouse button to look around. Use W, A, S and D to fly, E to rise and Q to descend. Left Shift increases speed. Alt and the right mouse button orbit a selection. G moves the selected transform to the editor camera, so it changes the scene.

## Transform tools

Drop a [prefab](Prefabs.md) from Library into Scene to place it at its saved transform. To edit its source in isolation, double-click the asset and use **Save** or **Back** in the top toolbar.

Select a visible object by clicking it or use the [Hierarchy](Hierarchy.md). W moves, E rotates and R scales the selection when you are outside camera navigation. Translation and rotation handles use world axes. Scale is local. For precise values use the [Inspector](Inspector.md).

## Debug geometry

[Scene gizmos](../Scripting/Gizmos.md) draw editor-only previews. A scripted handle receives the mouse before object picking or the built-in tools. If a click changes a radius instead of selecting the mesh, select it in Hierarchy.

The colliders, joints and character controller of the selected object are outlined. Turn on **Show colliders** in the Scene toolbar to outline every collider in the scene. Edit their sizes in the [Inspector](Inspector.md#physics).

## Related

[Transform](../API/Transform.md) · [Configuration](Configuration.md)
