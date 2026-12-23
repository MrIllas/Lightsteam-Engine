# RigidbodyConstraints

**Namespace**  `Lightsteam`
**Underlying type**  int

World axes that a [Rigidbody](Rigidbody.md) cannot move along or turn around. Combine values with `|`.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
var body = gameObject.GetComponent<Rigidbody>();
body.Constraints = RigidbodyConstraints.FreezePositionZ | RigidbodyConstraints.FreezeRotation;
```

## None

`None = 0`

The body moves and turns freely. This is the default.

## FreezePositionX

`FreezePositionX = 1`

Stops movement along the world X axis.

## FreezePositionY

`FreezePositionY = 2`

Stops movement along the world Y axis.

## FreezePositionZ

`FreezePositionZ = 4`

Stops movement along the world Z axis.

## FreezePosition

`FreezePosition = 7`

Stops all movement.

## FreezeRotationX

`FreezeRotationX = 8`

Stops turning around the world X axis.

## FreezeRotationY

`FreezeRotationY = 16`

Stops turning around the world Y axis.

## FreezeRotationZ

`FreezeRotationZ = 32`

Stops turning around the world Z axis.

## FreezeRotation

`FreezeRotation = 56`

Stops all turning. Useful for characters that must stay upright.

## FreezeAll

`FreezeAll = 63`

Stops all movement and turning.

## See also

[Rigidbody](Rigidbody.md)
