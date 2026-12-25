# GameObject

**Namespace**  `Lightsteam`
**Inherits**  System.Object

A node in the current scene. Keep references on the engine thread. Destruction and hierarchy edits commit after LateUpdate. A stale wrapper can throw ObjectDisposedException after removal or a scene change. Every lookup returns a new wrapper, so compare `Id` instead of using `==`.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
var target = GameObject.Find("Target");
if (target != null) Debug.Log(target.Id);
```

## Id

`string Id { get; }`

Stable identifier used for lookup and saved references.

## Active

`bool Active { get; set; }`

Controls the node's local active state. Inactive ancestors also suppress execution. Defaults to true.

## Name

`string Name { get; set; }`

Human-readable scene name. Names need not be unique.

## Parent

`GameObject Parent { get; set; }`

The parent object. For a top-level object this is [Scene.Root](Scene.md#root). Set null to move the object to the top level. The change applies after LateUpdate, and the object keeps its local position, rotation and scale. An object cannot be placed below itself: this throws `InvalidOperationException`.

## Children

`GameObject[] Children { get; }`

Returns a snapshot of direct children. Re-read it after a hierarchy change.

## transform

`Transform transform { get; }`

Returns the spatial component on the owner or null when absent.

## IsValid

`bool IsValid { get; }`

True while the object belongs to the current session and still exists. Check cached references after destruction or a scene change.

## ActiveInHierarchy

`bool ActiveInHierarchy { get; }`

True when the object's own Active flag and every ancestor's flag are set.

## Layer

`int Layer { get; set; }`

Layer index from 0 to 31. Use [LayerMask](LayerMask.md) to look up names or filter raycasts. Layer 2 is excluded from default raycasts. Defaults to 0. Another index throws `InvalidOperationException`.

## Create

`static GameObject Create(string name = "GameObject")`

Returns a new object with a transform and the supplied name. Its transform is immediately usable.

## Find

`static GameObject Find(string name)`

Returns the first matching name in hierarchy order or null. Use an ID for unambiguous selection. Inactive objects count too. An object created in this frame is found from the next frame on.

## FindById

`static GameObject FindById(string id)`

Returns the object with the supplied scene UUID or null when absent.

## Destroy

`void Destroy()`

`void Destroy(float delay)`

Requests removal of the object and its descendants after the optional delay in scaled seconds. Discard cached references after the hierarchy commits. `IsValid` stays true until then. The scene root cannot be destroyed.

## GetComponent

`T GetComponent<T>() where T : Component`

Returns the first matching component of type T or null. T must derive from Component.

## GetComponents

`T[] GetComponents<T>() where T : Component`

Returns the matches for component type T as an array, empty when none exist. Use `GetComponents<Component>()` to get every component.

## FindAll

`static GameObject[] FindAll(string name, bool includeInactive = false)`

Returns objects whose names match exactly, in hierarchy order. Pass true to include inactive nodes. The scene root is excluded. A null name throws `ArgumentNullException`.

## FindObjectsOfType

`static T[] FindObjectsOfType<T>(bool includeInactive = false) where T : Component`

Returns every matching component on committed scene objects, excluding the root. T must derive from Component. Cache frequent lookups and check IsValid before reuse.

## AddComponent

`T AddComponent<T>() where T : Component`

`Component AddComponent(System.Type type)`

Adds a concrete behaviour, [collider](Collider.md), [Rigidbody](Rigidbody.md), [CharacterController](CharacterController.md), [joint](Joint.md), Transform, Camera, MeshRenderer or [Light](Light.md) to the runtime object. A missing Transform is added automatically, and a joint also adds a missing Rigidbody. Use [Destroy](Behaviour.md#destroy) to remove a specific instance. A new behaviour runs Awake, OnEnable and Start at the beginning of the next frame, so you can set its fields right after this call.

Each object can have one of each native renderer, camera, light, rigidbody, character controller and transform. Assign a material through [MeshRenderer.SharedMaterial](MeshRenderer.md#sharedmaterial). Multiple colliders, joints and behaviours are supported. See [RequireComponentAttribute](RequireComponentAttribute.md) and [DisallowMultipleComponentAttribute](DisallowMultipleComponentAttribute.md).

A second component where only one is allowed throws `InvalidOperationException`. An abstract type, or a type that is not a component, throws `ArgumentException`.

```csharp
var target = GameObject.Create("Target");
var box = target.AddComponent<BoxCollider>();
box.Size = new Vector3(1, 2, 1);
```

## CreatePrimitive

`static GameObject CreatePrimitive(PrimitiveType type)`

Creates a spatial object with the packaged mesh, default material and matching collider. See [PrimitiveType](PrimitiveType.md). Works only during Play.

## Instantiate

`static GameObject Instantiate(GameObject original, GameObject parent = null)`

`static GameObject Instantiate(GameObject original, Vector3 position, Quaternion rotation, GameObject parent = null)`

`static GameObject Instantiate(Prefab original, GameObject parent = null)`

`static GameObject Instantiate(Prefab original, Vector3 position, Quaternion rotation, GameObject parent = null)`

Creates an independent hierarchy from a live object or a [Prefab](Prefab.md). The optional position and rotation are in world space and require a transform. Without a pose, a parented copy uses the original local transform. An unparented live clone keeps its world position and rotation. The scene root cannot be cloned. Works only during Play. A null original throws `ArgumentNullException`, and an all-zero rotation throws `ArgumentException`.

References within the hierarchy point at the new copies. References to other live scene objects remain external. Script fields follow Inspector serialization rules. The clone has fresh component identities and private runtime materials. Configure the returned object before its new behaviours run. Scene searches see it after the hierarchy commits.

## GetComponentInParent

`T GetComponentInParent<T>(bool includeInactive = false) where T : Component`

Searches the owner first, then its ancestors. Returns the first match or null. Pass true to include inactive ancestors.

## GetComponentInChildren

`T GetComponentInChildren<T>(bool includeInactive = false) where T : Component`

Returns the first matching component in depth-first order or null. The owner is always searched. Inactive descendants are skipped unless requested.

## GetComponentsInChildren

`T[] GetComponentsInChildren<T>(bool includeInactive = false) where T : Component`

Returns all matches on the owner and its descendants in depth-first order. Pass true to include inactive descendants.

## TryGetComponent

`bool TryGetComponent<T>(out T component) where T : Component`

Returns true and assigns the first matching component, or false and null. The type must derive from [Component](Component.md).

## See also

[Component](Component.md) · [C# behaviours](../Scripting/Behaviours.md)
