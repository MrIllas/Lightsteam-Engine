# Inspector

Open **Panels > Inspector** and select an object in Scene or Hierarchy, or an asset in the Library. Click the lock beside the **⋮** window menu to keep inspecting that selection while you work elsewhere. Unlock to follow your latest selection. The lock stays visible but disabled when there is nothing to inspect. If you [hide the tab bar](../Getting-started/Overview.md#hiding-a-tab-bar), right-click the corner triangle and choose **Lock**. The triangle is highlighted while the Inspector is locked. **Show Debug** in the window menu adds IDs.

When you clear the selection, the unlocked Inspector stays open and blank. You can move, resize or dock it.

The object name, active state, layer and search stay above the scrolling list. When you change the layer of an object with children, the Inspector asks whether to apply it to all children as well. All components start expanded. Click a heading to collapse it. Filter by component or property name. Clearing the filter restores the sections you had open. Drag the divider to resize the label column. Click a numeric field to type a value or drag to adjust it.

Select several objects in the [Hierarchy](Hierarchy.md) to edit them together. A dash means that the values differ. Drag a numeric field to adjust each value by the same amount, or type to give them all one value. Decimal fields show up to two decimals, or more for values below 0.01. Click a field to see and edit the full value. Changing X preserves each object's Y and Z. The Inspector shows common components and matches repeated shapes and behaviours by type and order. A selection with a [locked](Hierarchy.md#visibility-and-locking) object is read-only.

## Reference fields

A reference field holds an asset, a node, a component or a script. The same field appears in the
Inspector and in windows such as Lighting, Project Settings and Timeline.

- Double-click the name to show the asset in the Library or frame the node in the Scene.
- Click the round button, or an empty field, to open the picker.
- Drag an asset from the Library, or a node from the Hierarchy or [Find](Scene.md#find-nodes), onto the field.
- Click the eyedropper of a node field, then click a node in the Scene. Press **/** to search the entire
  scene instead, including nodes with no position.

### Object picker

The picker lists only what fits the field. Type part of a name or path to search. Each choice applies
at once, so you can compare results in the Scene while the window stays open.

| Input | Action |
| --- | --- |
| Click or arrow keys | Try a result |
| Double-click or **Enter** | Accept and close |
| **Escape** | Restore the value from before you opened the picker |

Closing the window, selecting another object, saving, undoing or starting Play accepts the current
choice. All the choices you try count as one undo step. A saved asset, such as a material, changes on
disk only when you accept.

Use the slider to resize the pictures, or move it to the left for a list with paths. Point at a node in
the list to highlight it in the Scene. If you drop a model with several meshes onto a mesh field, the
picker lists the meshes of that model.

## Keep on Stop

1. Start [Play](Game.md). You can pause while you tune values.
2. Check **Keep** beside a component to keep its final properties. Check **Keep on Stop** at the top to include the name, layer, active state and all components on each selected node. To include every object, clear the Hierarchy filter, focus the Hierarchy and press **Ctrl+A** first.
3. Click **Review Keep on Stop** at the top of Inspector to see all pending choices by object.
   **Remove** drops one choice. **Remove object** drops all choices for that object. Both
   leave the running scene alone.
4. Stop Play and open **Keep on Stop results**. The report lists what changed, what stayed
   the same and why a value was skipped. For example, a Transform can be skipped if the
   object changed parent. Choose **Dismiss results** when you finish reviewing.
5. Press **Ctrl+Z** once to undo the whole batch, or save the scene to keep it on disk.

You can change your choices until Stop. They reset for each run. The Inspector takes the final values, including changes made by scripts or physics before you checked the box. Unchecked properties revert. If gameplay loads another scene, the editor takes the values just before the original scene closes.

Only existing, unlocked nodes and components in the original scene are eligible. Spawns, deletions, reparenting, simulation state such as velocity, and references to temporary objects stay in Play. If a node changed parent, its local Transform is skipped. A kept renderer with modified material properties gets a separate [material](../Assets/Materials.md).

## Components

Search **Add Component** for a built-in component or compiled C# behaviour. Use the arrow keys and Enter to add it. You can also drag a C# file onto the button. The active state of an object affects its children. The checkbox beside a component title affects only that component.

Right-click a heading or open its three-dot menu to reset, copy, paste, duplicate or remove a component. Right-click a property label to reset or copy just that value. You can copy values in Play and paste them after Stop. Stop Play before adding, removing or reordering components.

| Component | Purpose |
| --- | --- |
| **Transform** | Position, rotation and scale relative to the parent. See [Transform](../API/Transform.md). |
| **Mesh renderer** | Draws a mesh with a [material](../Assets/Materials.md). Drop both from the [Library](Library.md). Edits to the material affect every object that uses it. **Normals** draws the normals of the mesh in Scene. |
| **Light** | A directional, point or spot [light](../API/Light.md). |
| **Camera** | Choose the main camera, lens, background, output, layers and viewport. See [camera setup](Game.md#cameras) and the [Camera API](../API/Camera.md). |
| **Colliders** | Shapes for physics and raycasts. See [below](#colliders). |
| **Rigidbody**, **Character Controller**, **Joints** | Movement by [physics](#physics). |
| **Script** | Your [behaviours](../Scripting/Behaviours.md), each with its own fields. |
| **Lightsteam UI** | Canvas, controls and layout of a [game interface](Game-UI.md). The [UI reference](../API/Interface.md) explains every property. |

Select the root and click **Open Lighting** to change [ambient light, sky and fog](Lighting.md).

## Colliders

Choose **Add Component > Colliders** and pick a **BoxCollider**, **SphereCollider**, **CapsuleCollider** or **MeshCollider**. An object can have several. New primitives already have one.

- **Is Trigger** reports contacts but lets objects pass through.
- **Friction** and **Bounciness** set the surface. Friction is 0.6 and bounciness 0 at first.
- **Convex** wraps a mesh collider in its convex hull. Moving bodies always use the hull.
- **Enabled** turns off one shape. **Active** on the group turns off all of them.

A mesh collider follows the mesh of the object. Use the **Layer** of the object to decide [what it collides with](Project-Settings.md#layers).

## Physics

The scene uses metres, kilograms and seconds. A new cube is one metre wide.

- **Add Component > Physics > Rigidbody** lets physics move the object. Its children's colliders move with it, unless a child has its own Rigidbody. **Kinematic** is for objects that only scripts move, such as a moving platform. **Freeze position** and **Freeze rotation** lock world axes. **Continuous collision** is for fast, small objects. See [Rigidbody](../API/Rigidbody.md).
- **Add Component > Physics > Character Controller** adds a capsule that a script moves. See [CharacterController](../API/CharacterController.md).
- **Add Component > Joints** connects the object to another one, or to the world when **Connected to** is empty. Drop an object from the Hierarchy there. Choose a [fixed](../API/FixedJoint.md), [hinge](../API/HingeJoint.md), [slider](../API/SliderJoint.md), [distance](../API/DistanceJoint.md) or [ball](../API/BallJoint.md) joint. A joint adds a missing Rigidbody.

[Scene](Scene.md#gizmos) can outline these components. Set gravity and layer collisions in [Project Settings](Project-Settings.md#physics).

## Inspector and saved data

An object can have several behaviours, including several of the same class. Drag a behaviour heading or use **Move Up** and **Move Down** to change the order in which they run. With one node selected, the number on each heading shows its place in that order. **Reassign** connects an entry to another class. Double-click the heading to open its source.

### Which fields appear

Public fields that you can change from code appear by default. Static, constant and readonly fields do not.

| Attribute | Effect |
| --- | --- |
| [`[SerializeField]`](../API/SerializeFieldAttribute.md) | Shows and saves a private field |
| [`[HideInInspector]`](../API/HideInInspectorAttribute.md) | Saves a field without showing it |
| [`[Header("Movement")]`](../API/HeaderAttribute.md) | Starts a section |
| [`[Tooltip("Metres per second")]`](../API/TooltipAttribute.md) | Shows help |
| [`[Range(0, 20)]`](../API/RangeAttribute.md) | Shows a slider |

Supported types:

- numbers, `bool`, `string` and enums
- [Vector2](../API/Vector2.md), Vector3, Vector4, Quaternion and Color
- [Vector2Int](../API/Vector2Int.md), Vector3Int, [Rect](../API/Rect.md) and [Bounds](../API/Bounds.md)
- [AnimationCurve](../API/AnimationCurve.md)
- [GameObject](../API/GameObject.md), components, [UI components](../API/Interface.md), colliders, joints and your own behaviours
- assets: Resource, Mesh, Texture, RenderTexture, Skybox, Material, Shader and Prefab
- one-dimensional arrays and `List<T>` of these

Assets, objects and components use [reference fields](#reference-fields). Compare the paths in the
picker to distinguish two materials named `Wood`.

If you drop a node with two matching colliders onto a collider field, **Choose an instance**
lists those two colliders in Inspector order. Choose one to assign it or press **Escape** to
leave the reference unchanged.

### Curves

Click the preview of an [AnimationCurve](../API/AnimationCurve.md) field to edit it.

| Action | Effect |
| --- | --- |
| Double-click an empty spot | Adds a key |
| Drag a key | Moves it, up to the keys beside it |
| Right-click a key | Deletes it |

Click a key to type its time and value and to change its slopes. **Smooth** follows the neighbouring keys, **Flat** levels the curve there and **Delete key** removes it. **Before first key** and **After last key** choose the [wrap mode](../API/WrapMode.md). **Null** clears the field and **Create** starts a new curve.

### How values are saved

The scene stores only the values you changed. A field without a change starts with the value in the code, so editing that initial value affects every untouched object.

Values stay in the scene when a class or field is renamed or missing. The Inspector then reports them. Restore the old name, reassign the entry or remove the value with **Reset override...**. Play checks the current scene and an export checks every enabled scene.

Duplicating an object also redirects references inside the copy. References to other objects stay the same.

### Prefab instances

On a [prefab instance](Prefabs.md#overrides), **Overrides** lists the changes and can revert each one. Check the path shown before you apply them to the prefab.

[Behaviour](../API/Behaviour.md) · [Code Editor](Code-Editor.md)
