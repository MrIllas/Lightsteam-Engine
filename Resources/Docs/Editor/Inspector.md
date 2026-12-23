# Inspector

Select several objects in [Hierarchy](Hierarchy.md) to edit their shared properties. A dash marks different values. Transform axes can be changed individually. Only compatible collider and behaviour entries at the same position in the component list are shown together. A selection containing locked objects is read-only.

**View > Scene & Game > Inspector** edits the selected object's name, active state and components. The window options include **Show Debug** for identifiers such as the object UUID.

## Components

Use **Add Component** for available components and compiled C# classes. An object's active state affects its branch. A component's Active control affects that component. Removing one can invalidate references in scripts.

- **Transform** controls translation, rotation and scale relative to the parent. See [Transform](../API/Transform.md).
- **Mesh renderer** supplies geometry and binds a [material](../Assets/Materials.md). Select or drop a material, choose its shader and edit its properties and render state. Edits affect all users of that asset. Assign the appropriate mesh from an expanded model in the [Library](Library.md). Change it during Play with [MeshRenderer.Mesh](../API/MeshRenderer.md#mesh).
- **Light** controls directional, point or spot lighting. Adjust [color, intensity, range and cone angles](../API/Light.md). Select the scene root to change ambient light.
- **Camera** supplies the Game view. Select the main camera under **Configuration > Game**. Use the [Camera API](../API/Camera.md) to adjust the field of view and clipping planes during Play.
- **Rigidbody**, **Character Controller**, colliders and joints are listed under [Colliders](#colliders) and [Physics](#physics).
- **Script** holds ordered behaviour instances with their own fields and enabled flags.

## Colliders

Select an object, then choose **Add Component > Colliders** and pick **BoxCollider**, **SphereCollider**, **CapsuleCollider** or **MeshCollider**. Repeat to combine several shapes. Adding a collider supplies a missing Transform. Expand **Colliders** to change local dimensions, toggle **Enabled** per shape, set **Is Trigger** or choose **Remove collider**. The group's **Active** setting affects all its shapes.

New cubes get a box, spheres get a sphere, and cylinders, planes and quads get a mesh collider. Existing objects retain their saved components. A mesh collider follows the assigned mesh. If a cast misses, check the mesh, active hierarchy, trigger policy and **Layer** selector. See [Physics](../API/Physics.md) and [Project Settings > Layers](Project-Settings.md#layers).

Set **Friction** and **Bounciness** for each collider. **Convex** makes a mesh collider use the convex hull of its mesh. Dynamic bodies always use the hull.

## Physics

The scene uses metres, kilograms and seconds. A new cube is one metre wide.

- **Add Component > Physics > Rigidbody** lets physics move the object. Child colliders without their own Rigidbody move with it. Turn on **Kinematic** for objects that only scripts move, such as platforms. **Freeze position** and **Freeze rotation** lock world axes. Turn on **Continuous collision** for fast, small objects. See [Rigidbody](../API/Rigidbody.md).
- **Add Component > Physics > Character Controller** adds a capsule that a script moves. See [CharacterController](../API/CharacterController.md).
- **Add Component > Joints** connects the object to another one or to the world. Drop an object from Hierarchy onto **Connected to**. Choose a [fixed](../API/FixedJoint.md), [hinge](../API/HingeJoint.md), [slider](../API/SliderJoint.md), [distance](../API/DistanceJoint.md) or [ball](../API/BallJoint.md) joint. A joint adds a missing Rigidbody, which cannot be removed while a joint needs it.

[Scene](Scene.md#debug-geometry) outlines the physics components of the selected object. Set gravity and layer collisions in [Project Settings](Project-Settings.md#physics).

## Inspector and saved data

On linked [prefab instances](Prefabs.md#overrides), expand **Overrides** to review and revert individual changes. Check the displayed asset path before applying to a nested or containing prefab.

A script source has a stable UUID in its .meta file, a class has a fully qualified CLR name, and each attachment has an instance UUID. An ordered **Script** component holds all entries on a GameObject. Use **Attach script**, drop a script asset there, or choose the class in **Add Component**. Entries have independent toggles, Up, Down, Remove, Open and Reassign. **Duplicate hierarchy** remaps internal object, component-owner and script references, including collections. External references stay unchanged.

Public mutable instance fields appear by default. Use `[SerializeField]` for private fields, `[HideInInspector]` to retain serialized data without showing an editor, `[Header("Movement")]` to start a section, `[Tooltip("Metres per second")]` for help and `[Range(0,20)]` for numeric sliders. Static, constant and readonly fields are excluded. Scripts can use booleans, integer and floating-point fields, strings, enums, Vector2/3/4, Quaternion, Color, GameObject, concrete component wrappers, Behaviour subclasses, Collider and Joint and their types, Resource, Mesh, Texture, Material, Shader, Prefab, arrays and `List<T>`. The scene JSON uses native numbers, so decimal precision beyond a double is not preserved. Avoid duplicate serialized field names in inheritance chains.

Use the reference picker to select a specific [Collider](../API/Collider.md) or [Joint](../API/Joint.md) when an object has several. Use [Material](../API/Material.md), [Shader](../API/Shader.md) and [Prefab](../API/Prefab.md) fields for reusable assets. Use [MeshRenderer](../API/MeshRenderer.md) for the component on an object.

Use pickers or drag hierarchy nodes and assets onto references. None clears a reference. Collections have add, remove and null controls. Saved overrides contain a type name, value and reference-remapping flag. A field with no override starts with its initializer. Hidden overrides survive save, recompilation and reassignment. Missing or incompatible fields and references are reported and retained. Repair by reassigning, restoring a type or field, choosing another reference or explicitly resetting an obsolete override. Playback validates the starting scene. Export validates every enabled scene and collects resources from typed fields and collections. Add dynamically selected assets to Additional resources in Build Settings.

[Behaviour](../API/Behaviour.md) · [Code Editor](Code-Editor.md)
