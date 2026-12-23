# ContactPoint

**Namespace**  `Lightsteam`
**Inherits**  System.ValueType

One point where two colliders touch. Read it from [Collision.Contacts](Collision.md#contacts).

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
// public override void OnCollisionStay(Collision collision)
foreach (var contact in collision.Contacts)
    Debug.DrawRay(contact.Point, contact.Normal, Color.Red);
```

## Point

`Vector3 Point { get; }`

World position of the contact.

## Normal

`Vector3 Normal { get; }`

World direction that points toward the object that receives the callback.

## Separation

`float Separation { get; }`

Distance between the surfaces in metres. Negative while the objects overlap.

## See also

[Collision](Collision.md) · [Behaviour](Behaviour.md)
