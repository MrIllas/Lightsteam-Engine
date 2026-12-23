# GameObject

**Namespace**  `Lightsteam`
**Inherits**  System.Object

A node in the current scene. Keep references on the engine thread. Destruction and hierarchy edits commit after LateUpdate. A stale wrapper can throw ObjectDisposedException after removal or a scene change.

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

Controls the node's local active state. Inactive ancestors also suppress execution.

## Name

`string Name { get; set; }`

Human-readable scene name. Names need not be unique.

## Parent

`GameObject Parent { get; set; }`

Gets or changes the parent reference. Avoid hierarchy cycles.

## Children

`GameObject[] Children { get; }`

Returns a snapshot of direct children. Re-read it after a hierarchy change.

## transform

`Transform transform { get; }`

Returns the spatial component on the owner or null when absent.

## Create

`static GameObject Create(string name = "GameObject")`

Returns a new object with a transform and the supplied name. Its transform is immediately usable.

## Find

`static GameObject Find(string name)`

Returns the first matching name in hierarchy order or null. Use an ID for unambiguous selection.

## FindById

`static GameObject FindById(string id)`

Returns the object with the supplied scene UUID or null when absent.

## Destroy

`void Destroy()`

`void Destroy(float delay)`

Requests removal of the object and its descendants after the optional delay in scaled seconds. Discard cached references after the hierarchy commits.

## GetComponent

`T GetComponent<T>()`

Returns the first matching component of type T or null. T must derive from Component.

## GetComponents

`T[] GetComponents<T>()`

Returns the matches for component type T as an array, empty when none exist.

## IsValid

`bool IsValid { get; }`

True while the object belongs to the current session and still exists. Check cached references after destruction or a scene change.

## ActiveInHierarchy

`bool ActiveInHierarchy { get; }`

True when the object's own Active flag and every ancestor's flag are set.

## Layer

`int Layer { get; set; }`

Layer index from 0 to 31. Use [LayerMask](LayerMask.md) to look up names or filter raycasts. Layer 2 is excluded from default raycasts.

## FindAll

`static GameObject[] FindAll(string name, bool includeInactive = false)`

Returns objects whose names match exactly, in hierarchy order. Pass true to include inactive nodes. The scene root is excluded.

## FindObjectsOfType

`static T[] FindObjectsOfType<T>(bool includeInactive = false)`

Returns every matching component on committed scene objects, excluding the root. T must derive from Component. Cache frequent lookups and check IsValid before reuse.

## AddComponent

`T AddComponent<T>()`

`Component AddComponent(System.Type type)`

Adds a concrete behaviour, [collider](Collider.md), [Rigidbody](Rigidbody.md), [CharacterController](CharacterController.md), [joint](Joint.md), Transform, Camera, MeshRenderer or [Light](Light.md) to the runtime object. A missing Transform is added automatically, and a joint also adds a missing Rigidbody. Use [Destroy](Behaviour.md#destroy) to remove a specific instance.

Each object can have one of each native renderer, camera, light, rigidbody, character controller and transform. Assign a material through [MeshRenderer.SharedMaterial](MeshRenderer.md#sharedmaterial). Multiple colliders, joints and behaviours are supported. See [RequireComponentAttribute](RequireComponentAttribute.md) and [DisallowMultipleComponentAttribute](DisallowMultipleComponentAttribute.md).

```csharp
var target = GameObject.Create("Target");
var box = target.AddComponent<BoxCollider>();
box.Size = new Vector3(1, 2, 1);
```

## CreatePrimitive

`static GameObject CreatePrimitive(PrimitiveType type)`

Creates a spatial object with the packaged mesh, default material and matching collider. See [PrimitiveType](PrimitiveType.md).

## Instantiate

`static GameObject Instantiate(GameObject original, GameObject parent = null)`

`static GameObject Instantiate(GameObject original, Vector3 position, Quaternion rotation, GameObject parent = null)`

`static GameObject Instantiate(Prefab original, GameObject parent = null)`

`static GameObject Instantiate(Prefab original, Vector3 position, Quaternion rotation, GameObject parent = null)`

Creates an independent hierarchy from a live object or a [Prefab](Prefab.md). The optional position and rotation are in world space and require a transform. Without a pose, a parented copy uses the original local transform. An unparented live clone keeps its world position and rotation. The scene root cannot be cloned.

References within the hierarchy point at the new copies. References to other live scene objects remain external. Script fields follow Inspector serialization rules. The clone has fresh component identities and private runtime materials. Configure the returned object before its new behaviours run. Scene searches see it after the hierarchy commits.

## GetComponentInParent

`T GetComponentInParent<T>(bool includeInactive = false)`

Searches the owner first, then its ancestors. Returns the first match or null. Pass true to include inactive ancestors.

## GetComponentInChildren

`T GetComponentInChildren<T>(bool includeInactive = false)`

Returns the first matching component in depth-first order or null. The owner is always searched. Inactive descendants are skipped unless requested.

## GetComponentsInChildren

`T[] GetComponentsInChildren<T>(bool includeInactive = false)`

Returns all matches on the owner and its descendants in depth-first order. Pass true to include inactive descendants.

## TryGetComponent

`bool TryGetComponent<T>(out T component)`

Returns true and assigns the first matching component, or false and null. The type must derive from [Component](Component.md).

## See also

[Component](Component.md) · [C# behaviours](../Scripting/Behaviours.md)
