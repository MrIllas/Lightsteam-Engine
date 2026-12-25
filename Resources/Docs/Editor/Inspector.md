# Inspector

**View > Scene & Game > Inspector** edits the selected object: its name, active state, layer and components. The window menu has **Show Debug**, which adds IDs.

Select several objects in the [Hierarchy](Hierarchy.md) to edit them together. A dash means that the values differ. Only components that all of them have are shown. A selection with a [locked](Hierarchy.md#visibility-and-locking) object is read-only.

## Components

**Add Component** lists the built-in components and your compiled C# behaviours. The active state of an object also affects its children. The **Active** control of a component affects only that component.

| Component | Purpose |
| --- | --- |
| **Transform** | Position, rotation and scale relative to the parent. See [Transform](../API/Transform.md). |
| **Mesh renderer** | Draws a mesh with a [material](../Assets/Materials.md). Drop both from the [Library](Library.md). Edits to the material affect every object that uses it. **Normals** draws the normals of the mesh in Scene. |
| **Light** | A directional, point or spot [light](../API/Light.md). |
| **Camera** | A viewpoint. Choose the main camera under **Configuration > Diagnostics > Game**. See [Camera](../API/Camera.md). |
| **Colliders** | Shapes for physics and raycasts. See [below](#colliders). |
| **Rigidbody**, **Character Controller**, **Joints** | Movement by [physics](#physics). |
| **Script** | Your [behaviours](../Scripting/Behaviours.md), each with its own fields. |

Select the root of the scene to change **Ambient light**.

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

An object can have several behaviours, and several of the same class. **Up** and **Down** change their order, which is also the order in which they run. **Reassign** connects an entry to another class. **Open** shows its source.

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
- [GameObject](../API/GameObject.md), components, colliders, joints and your own behaviours
- assets: Resource, Mesh, Texture, Material, Shader and Prefab
- one-dimensional arrays and `List<T>` of these

Drag an object or asset onto a reference field, or use its picker. If an object has several colliders or joints, the picker lets you choose one.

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
