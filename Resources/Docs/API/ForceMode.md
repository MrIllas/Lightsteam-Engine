# ForceMode

**Namespace**  `Lightsteam`
**Underlying type**  int

Selects how [Rigidbody.AddForce](Rigidbody.md#addforce) and the other force methods use their value.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
var body = gameObject.GetComponent<Rigidbody>();
if (Input.GetKeyDown(Key.Space))
    body.AddForce(Vector3.Up * 5, ForceMode.VelocityChange);
```

## Force

`Force = 0`

Newtons, during one physics step. The result depends on the mass. This is the default. Call it in every FixedUpdate for a continuous push.

## Acceleration

`Acceleration = 1`

Metres per second squared, during one physics step. Ignores the mass.

## Impulse

`Impulse = 2`

Newton seconds, applied at once. The result depends on the mass. Use it for jumps, hits and explosions.

## VelocityChange

`VelocityChange = 3`

Metres per second, added at once. Ignores the mass.

## See also

[Rigidbody](Rigidbody.md)
