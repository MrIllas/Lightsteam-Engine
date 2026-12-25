# Collider

**Namespace**  `Lightsteam`
**Inherits**  [Component](Component.md)

A shape that other objects collide with and that [Physics](Physics.md) queries find. Attach colliders using [Inspector](../Editor/Inspector.md#colliders) or AddComponent. One object can have several. A collider without a [Rigidbody](Rigidbody.md) on its object or a parent is static. Contacts call the [collision and trigger callbacks](Behaviour.md#oncollisionenter). A size or value outside its limits throws `InvalidOperationException`.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
foreach (Collider shape in gameObject.GetComponents<Collider>())
    Debug.Log(shape.InstanceId);
```

## InstanceId

`string InstanceId { get; }`

Unique ID of this shape. Compare it to identify hits on a specific shape of a compound object.

## enabled

`bool enabled { get; set; }`

Controls participation in collisions and queries. A disabled Colliders group or inactive ancestor also excludes the shape. Defaults to true.

## IsTrigger

`bool IsTrigger { get; set; }`

False by default. Other objects pass through a trigger, and it calls [OnTriggerEnter](Behaviour.md#ontriggerenter) instead of OnCollisionEnter. In queries, trigger shapes participate according to [QueryTriggerInteraction](QueryTriggerInteraction.md).

## Friction

`float Friction { get; set; }`

From 0 to 100. Zero slides like ice. Defaults to 0.6. Two touching colliders use the square root of their friction values multiplied together.

## Bounciness

`float Bounciness { get; set; }`

From 0 to 1. One returns all the speed of an impact. Defaults to 0. Two touching colliders use the larger value.

## AttachedRigidbody

`Rigidbody AttachedRigidbody { get; }`

The [Rigidbody](Rigidbody.md) that moves this collider, on the same object or the nearest parent. Null for a static collider.

## Bounds

`Bounds Bounds { get; }`

World-space axis-aligned box enclosing the shape. This conservative box may be larger than the exact geometry.

## See also

[BoxCollider](BoxCollider.md) · [SphereCollider](SphereCollider.md) · [CapsuleCollider](CapsuleCollider.md) · [MeshCollider](MeshCollider.md) · [CharacterController](CharacterController.md) · [Rigidbody](Rigidbody.md) · [Physics](Physics.md)
