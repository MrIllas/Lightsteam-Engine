# Joint

**Namespace**  `Lightsteam`
**Inherits**  [Component](Component.md)

Base class of the joints that connect the object's [Rigidbody](Rigidbody.md) to another object or to the world. Adding a joint also adds a missing Rigidbody. The joint keeps the pose that both objects have when it starts, so place them first. An object can have several joints. A value outside its limits throws `InvalidOperationException`.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
var door = GameObject.Find("Door");
var hinge = door.AddComponent<HingeJoint>();
hinge.Anchor = Vector3.Left * 0.5f;
hinge.Axis = Vector3.Up;
hinge.BreakForce = 2000;
```

## InstanceId

`string InstanceId { get; }`

Unique ID of this joint. Compare it to tell several joints of one object apart.

## enabled

`bool enabled { get; set; }`

A disabled joint has no effect. A joint that breaks becomes disabled. Enabling it again connects the objects in their current pose. Defaults to true.

## ConnectedObject

`GameObject ConnectedObject { get; set; }`

The other object. Null connects to the world. An object without a Rigidbody counts as a fixed point. Defaults to null.

## Anchor

`Vector3 Anchor { get; set; }`

The position of the joint on this object, in local metres. Defaults to zero.

## BreakForce

`float BreakForce { get; set; }`

Newtons. The joint breaks when it needs a larger force to hold. Zero never breaks and is the default.

## CollideConnected

`bool CollideConnected { get; set; }`

Lets the two connected objects collide with each other. Defaults to false.

## See also

[FixedJoint](FixedJoint.md) · [HingeJoint](HingeJoint.md) · [SliderJoint](SliderJoint.md) · [DistanceJoint](DistanceJoint.md) · [BallJoint](BallJoint.md) · [Rigidbody](Rigidbody.md)
