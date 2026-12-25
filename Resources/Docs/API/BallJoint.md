# BallJoint

**Namespace**  `Lightsteam`
**Inherits**  [Joint](Joint.md)

Turns freely around one point, like a shoulder or the links of a chain.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
var link = gameObject.AddComponent<BallJoint>();
link.ConnectedObject = GameObject.Find("Previous link");
link.Anchor = Vector3.Up * 0.5f;
```

## Axis

`Vector3 Axis { get; set; }`

The local direction that the limit keeps inside a cone. Defaults to Y. Zero is not allowed.

## UseLimits

`bool UseLimits { get; set; }`

Limits the joint to ConeAngle. Defaults to false.

## ConeAngle

`float ConeAngle { get; set; }`

The largest angle between the axis and its starting direction, from 0 to 180 degrees. Defaults to 45.

## See also

[Joint](Joint.md) · [Rigidbody](Rigidbody.md)
