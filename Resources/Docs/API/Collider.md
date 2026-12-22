# Collider

**Namespace**  `Lightsteam`
**Inherits**  [Component](Component.md)

A shape used for spatial queries. Attach colliders using [Inspector](../Editor/Inspector.md#colliders) or AddComponent. The engine allows several colliders on one object. They do not simulate movement, resolve collisions or dispatch contact events.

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

Controls participation in queries. A disabled Colliders group or inactive ancestor also excludes the shape.

## IsTrigger

`bool IsTrigger { get; set; }`

False by default. Trigger shapes participate according to [QueryTriggerInteraction](QueryTriggerInteraction.md).

## Bounds

`Bounds Bounds { get; }`

World-space axis-aligned box enclosing the shape. This conservative box may be larger than the exact geometry.

## See also

[BoxCollider](BoxCollider.md) · [SphereCollider](SphereCollider.md) · [CapsuleCollider](CapsuleCollider.md) · [MeshCollider](MeshCollider.md) · [Physics](Physics.md)
