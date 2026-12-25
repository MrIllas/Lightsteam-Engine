# ContactPoint

**Namespace**  `Lightsteam`
**Inherits**  System.ValueType

One point where two colliders touch. Read it from [Collision.Contacts](Collision.md#contacts).

## Example

Inside a behaviour with `using Lightsteam;` in the file.

```csharp
public override void OnCollisionStay(Collision collision)
{
    foreach (var contact in collision.Contacts)
        Debug.DrawRay(contact.Point, contact.Normal, Color.Red);
}
```

## Constructor

`ContactPoint(Vector3 Point, Vector3 Normal, float Separation)`

Creates the value from the components in the order shown. The engine fills the points that callbacks receive.

## Point

`Vector3 Point { get; init; }`

World position of the contact.

## Normal

`Vector3 Normal { get; init; }`

World direction that points toward the object that receives the callback.

## Separation

`float Separation { get; init; }`

Distance between the surfaces in metres. Negative while the objects overlap.

## Operators

`static bool operator !=(ContactPoint left, ContactPoint right)`

`static bool operator ==(ContactPoint left, ContactPoint right)`

Equality compares stored components.

## ToString

`string ToString()`

Returns a readable representation of the current value.

## GetHashCode

`int GetHashCode()`

Returns a hash for use in collections. It is unsuitable as a persistent asset ID.

## Equals

`bool Equals(object obj)`

`bool Equals(ContactPoint other)`

Tests value equality across the stored components.

## Deconstruct

`void Deconstruct(out Vector3 Point, out Vector3 Normal, out float Separation)`

Copies the stored components into the corresponding output parameters.

## See also

[Collision](Collision.md) · [Behaviour](Behaviour.md)
