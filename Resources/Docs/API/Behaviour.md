# Behaviour

**Namespace**  `Lightsteam`
**Inherits**  [Component](Component.md)

Base class for C# gameplay scripts. Attach a concrete subclass to a game object. Use callbacks for engine access because the editor may construct instances during inspection. Overrides run in hierarchy and attachment order.

## OnAnimationEvent

Override `void OnAnimationEvent(AnimationEvent marker)` to receive [clip and sequence markers](AnimationEvent.md) on the same node.

## Example

```csharp
using Lightsteam;

public sealed class Spinner : Behaviour
{
    public override void WorldUpdate()
    {
        transform.Rotate(Vector3.Up * 60f * WorldTime.DeltaTime);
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

Runs after binding fields and references. Initialize per-instance state here. It also runs when the behaviour is disabled or its object is inactive. OnEnable and Start wait until both are active.

## OnEnable

`virtual void OnEnable()`

Runs when the instance becomes active, including initial activation.

## Start

`virtual void Start()`

Runs once before the first simulation callback of an active instance.

## FixedUpdate

`virtual void FixedUpdate()`

Runs before each physics step, 60 times per world second. A frame can run zero to eight steps. Apply forces to a [Rigidbody](Rigidbody.md) here.

## Update

`virtual void Update()`

Runs once per game frame after physics. Use [GameTime.DeltaTime](GameTime.md#deltatime) for camera or menu movement that continues during world pause.

## WorldUpdate

`virtual void WorldUpdate()`

Runs once after all Update callbacks when [WorldTime](WorldTime.md) advances. Multiply speeds by `WorldTime.DeltaTime` for simulation movement. Use FixedUpdate for forces.

## WorldLateUpdate

`virtual void WorldLateUpdate()`

Runs after all WorldUpdate callbacks on the same advancing frames. Use it to react to other objects' simulation changes before cameras follow them.

## LateUpdate

`virtual void LateUpdate()`

Runs after all frame and world updates, including on frames when the world stays paused. Use it to follow another object's final pose.

## OnCollisionEnter

`virtual void OnCollisionEnter(Collision collision)`

Runs after the physics step in which the object starts touching another one. Both objects receive it. At least one of them needs a [Rigidbody](Rigidbody.md) that is not kinematic, or a [CharacterController](CharacterController.md). The object with the Rigidbody receives the collisions of its child colliders. See [Collision](Collision.md) for the contact details.

## OnCollisionStay

`virtual void OnCollisionStay(Collision collision)`

Runs after every physics step while the objects keep touching. It stops when both bodies fall asleep.

## OnCollisionExit

`virtual void OnCollisionExit(Collision collision)`

Runs once when the objects stop touching. It also runs when the other object is destroyed or disabled.

## OnTriggerEnter

`virtual void OnTriggerEnter(Collider other)`

Runs when a collider starts touching a [trigger](Collider.md#istrigger). Both objects receive it, with the other collider as the argument. At least one of them needs a [Rigidbody](Rigidbody.md) or a [CharacterController](CharacterController.md). A child trigger also calls its own object.

## OnTriggerStay

`virtual void OnTriggerStay(Collider other)`

Runs after every physics step while the colliders keep touching.

## OnTriggerExit

`virtual void OnTriggerExit(Collider other)`

Runs once when the colliders stop touching. It also runs when the other object is destroyed or disabled, so check `other.IsValid`.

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

Runs when the active instance is deactivated. It also runs before OnDestroy, and after another callback of this behaviour threw an exception. Exceptions in the gizmo callbacks only stop the drawing.

## OnDestroy

`virtual void OnDestroy()`

Runs on removal. Release subscriptions and stop background work. It also runs for behaviours that were never active.

## OnApplicationQuit

`virtual void OnApplicationQuit()`

Runs for remaining instances during final shutdown before destruction.

## Instantiate

`static GameObject Instantiate(GameObject original, GameObject parent = null)`

`static GameObject Instantiate(GameObject original, Vector3 position, Quaternion rotation, GameObject parent = null)`

`static GameObject Instantiate(Prefab original, GameObject parent = null)`

`static GameObject Instantiate(Prefab original, Vector3 position, Quaternion rotation, GameObject parent = null)`

Creates an independent hierarchy from a live object or a [Prefab](Prefab.md). The optional position and rotation are in world space and require a transform. Without a pose, a parented copy uses the original local transform. An unparented live clone keeps its world position and rotation. The scene root cannot be cloned. Works only during Play. A null original throws `ArgumentNullException`, and an all-zero rotation throws `ArgumentException`.

References within the hierarchy point at the new copies. References to other live scene objects remain external. Script fields follow Inspector serialization rules. The clone has fresh component identities and private runtime materials. Configure the returned object before its new behaviours run. Scene searches see it after the hierarchy commits.

## Destroy

`static void Destroy(GameObject target, float delay = 0)`

`static void Destroy(Component target, float delay = 0)`

`static void Destroy(Material target)`

The material overload releases a [script-created material](Material.md#destroy) immediately. Detach it from its renderers first. Material assets are protected.

For objects and components, removal runs after the current update or the requested delay in scaled seconds. Destroying a GameObject removes its subtree. Passing a component removes that particular instance. A Transform, a component that another one requires, or a Rigidbody with joints cannot be removed individually: this throws `InvalidOperationException`. A null target is ignored.

```csharp
var marker = GameObject.CreatePrimitive(PrimitiveType.Cube);
Destroy(marker, 2f);
```

## See also

[WorldTime](WorldTime.md) · [C# behaviours](../Scripting/Behaviours.md)
