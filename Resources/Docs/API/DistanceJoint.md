# DistanceJoint

**Namespace**  `Lightsteam`
**Inherits**  [Joint](Joint.md)

Keeps two anchors between a minimum and a maximum distance. Use it for ropes, chains and springs. Both objects can turn freely.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
var rope = gameObject.AddComponent<DistanceJoint>();
rope.ConnectedAnchor = transform.Position + Vector3.Up * 3;
rope.MaxDistance = 3;
```

## ConnectedAnchor

`Vector3 ConnectedAnchor { get; set; }`

A local position on the connected object, or a world position when nothing is connected. Defaults to zero.

## MinDistance

`float MinDistance { get; set; }`

The shortest allowed distance in metres. Zero or more, and not larger than MaxDistance. Defaults to 0.

## MaxDistance

`float MaxDistance { get; set; }`

The longest allowed distance in metres. It cannot be smaller than MinDistance, so set MaxDistance first when you raise both. Defaults to 1.

## SpringFrequency

`float SpringFrequency { get; set; }`

How fast the joint swings back when it leaves the limits, from 0 to 1,000 hertz. Zero keeps the limits rigid and is the default.

## SpringDamping

`float SpringDamping { get; set; }`

From 0 to 1,000. Zero keeps swinging. One stops without swinging. Defaults to 0.5.

## See also

[Joint](Joint.md) · [Rigidbody](Rigidbody.md)
