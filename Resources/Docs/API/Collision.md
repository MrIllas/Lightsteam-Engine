# Collision

**Namespace**  `Lightsteam`
**Inherits**  System.Object

Describes one collision, seen from the object that receives the [callback](Behaviour.md#oncollisionenter).

## Example

Inside a behaviour with `using Lightsteam;` in the file.

```csharp
public override void OnCollisionEnter(Collision collision)
{
    if (collision.Impulse.Length() > 10)
        Debug.Log("Hard hit by " + collision.GameObject.Name);
}
```

## GameObject

`GameObject GameObject { get; }`

The other object. A collider below a [Rigidbody](Rigidbody.md) reports the object with the Rigidbody. In OnCollisionExit it can already be destroyed, so check `IsValid`.

## Transform

`Transform Transform { get; }`

Spatial component of the other object, or null when it was destroyed.

## Collider

`Collider Collider { get; }`

The collider of the other object that was hit.

## Rigidbody

`Rigidbody Rigidbody { get; }`

The body of the other object, or null for a static object.

## Contacts

`ContactPoint[] Contacts { get; }`

Where the objects touch. See [ContactPoint](ContactPoint.md). Empty in OnCollisionExit.

## Normal

`Vector3 Normal { get; }`

World direction of the first contact. It points toward the object that receives the callback.

## RelativeVelocity

`Vector3 RelativeVelocity { get; }`

The velocity of the other object seen from this one, in metres per second.

## Impulse

`Vector3 Impulse { get; }`

The push on this object during the physics step, in newton seconds.

## See also

[Behaviour](Behaviour.md) · [ContactPoint](ContactPoint.md) · [Collider](Collider.md) · [Rigidbody](Rigidbody.md)
