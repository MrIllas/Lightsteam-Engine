# Behaviour

**Namespace**  `Lightsteam`
**Inherits**  [Component](Component.md)

Base class for C# gameplay scripts. Attach a concrete subclass to a game object. Use callbacks for engine access because the editor may construct instances during inspection. Overrides run in hierarchy and attachment order.

## Example

```csharp
using Lightsteam;

public sealed class Spinner : Behaviour
{
    public override void Update()
    {
        transform.Rotate(Vector3.Up * 60f * Time.DeltaTime);
    }
}
```

## InstanceId

`string InstanceId { get; }`

Persistent ID of this script attachment. Two instances on one object have distinct IDs.

## enabled

`bool enabled { get; set; }`

Controls the component's enabled state. An inactive owner can still prevent callbacks.

## Awake

`virtual void Awake()`

Runs after binding fields and references. Initialize per-instance state here.

## OnEnable

`virtual void OnEnable()`

Runs when the instance becomes active, including initial activation.

## Start

`virtual void Start()`

Runs once before the first simulation callback of an active instance.

## FixedUpdate

`virtual void FixedUpdate()`

Runs at a fixed 60 Hz simulation interval. A frame can run zero to eight steps.

## Update

`virtual void Update()`

Runs once per simulation frame after fixed steps. Use Time.DeltaTime for movement.

## LateUpdate

`virtual void LateUpdate()`

Runs after Update across eligible instances. Use it to follow another object's final pose.

## OnDrawGizmos

`virtual void OnDrawGizmos()`

Submits Scene drawings and handles for an active instance, including in Edit mode.

## OnDrawGizmosSelected

`virtual void OnDrawGizmosSelected()`

Submits Scene drawings and handles while the owner is selected.

## OnDrawGameGizmos

`virtual void OnDrawGameGizmos()`

Draws [gizmos](Gizmos.md) and handles using the active game camera in Play and exported games. The callback runs on the live instance before simulation updates when Game is visible. Pause freezes the controls and drawing. A fault stops this callback on the affected instance.

## OnDisable

`virtual void OnDisable()`

Runs when the active instance is deactivated.

## OnDestroy

`virtual void OnDestroy()`

Runs on removal. Release subscriptions and stop background work.

## OnApplicationQuit

`virtual void OnApplicationQuit()`

Runs for remaining instances during final shutdown before destruction.

## Instantiate

`static GameObject Instantiate(GameObject original, GameObject parent = null)`

`static GameObject Instantiate(GameObject original, Vector3 position, Quaternion rotation, GameObject parent = null)`

`static GameObject Instantiate(Prefab original, GameObject parent = null)`

`static GameObject Instantiate(Prefab original, Vector3 position, Quaternion rotation, GameObject parent = null)`

Creates an independent hierarchy from a live object or a [Prefab](Prefab.md). The optional position and rotation are in world space and require a transform. Without a pose, a parented copy uses the original local transform. An unparented live clone keeps its world position and rotation. The scene root cannot be cloned.

References within the hierarchy point at the new copies. References to other live scene objects remain external. Script fields follow Inspector serialization rules. The clone has fresh component identities and private runtime materials. Configure the returned object before its new behaviours run. Scene searches see it after the hierarchy commits.

## Destroy

`static void Destroy(GameObject target, float delay = 0)`

`static void Destroy(Component target, float delay = 0)`

`static void Destroy(Material target)`

The material overload releases a [script-created material](Material.md#destroy) immediately. Detach it from its renderers first. Material assets are protected.

For objects and components, removal runs after the current update or the requested delay in scaled seconds. Destroying a GameObject removes its subtree. Passing a component removes that particular instance. A Transform or a required dependency cannot be removed individually.

```csharp
var marker = GameObject.CreatePrimitive(PrimitiveType.Cube);
Destroy(marker, 2f);
```

## See also

[Time](Time.md) · [C# behaviours](../Scripting/Behaviours.md)
