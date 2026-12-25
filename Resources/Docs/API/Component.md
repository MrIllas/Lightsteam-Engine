# Component

**Namespace**  `Lightsteam`
**Inherits**  System.Object

Base class of wrappers attached to a scene object. Obtain a component from its owner. A wrapper depends on the lifetime of that owner and must stay on the engine thread. Lookups of engine components and colliders return new wrappers. Compare the `Id` of their `gameObject`, or the `InstanceId` of a [Collider](Collider.md#instanceid) or [Joint](Joint.md#instanceid), instead of using `==`.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
Component camera = gameObject.GetComponent<Camera>();
if (camera != null) Debug.Log(camera.gameObject.Name);
```

## gameObject

`GameObject gameObject { get; }`

Returns the owning object. Throws `ObjectDisposedException` when the component or its owner no longer exists.

## transform

`Transform transform { get; }`

Returns the spatial component on the owner or null when absent.

## enabled

`bool enabled { get; set; }`

Controls the component's enabled state. An inactive owner can still prevent callbacks.

## IsValid

`bool IsValid { get; }`

True while this specific component is attached to a valid object. A replacement of the same type has a different identity.

## GetComponent

`T GetComponent<T>() where T : Component`

Returns the first matching component on this owner or null.

## GetComponents

`T[] GetComponents<T>() where T : Component`

Returns all matching components on this owner, including repeated scripts and colliders.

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

[GameObject](GameObject.md) · [C# behaviours](../Scripting/Behaviours.md)
