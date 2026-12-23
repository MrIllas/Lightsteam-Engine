# HingeJoint

**Namespace**  `Lightsteam`
**Inherits**  [Joint](Joint.md)

Turns around one axis, like a door or a wheel. Angles are in degrees from the starting pose.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
var hinge = gameObject.AddComponent<HingeJoint>();
hinge.Axis = Vector3.Up;
hinge.UseLimits = true;
hinge.MinAngle = 0;
hinge.MaxAngle = 90;
```

## Axis

`Vector3 Axis { get; set; }`

The axis in local space. Defaults to X. Zero is not allowed.

## UseLimits

`bool UseLimits { get; set; }`

Keeps the angle between MinAngle and MaxAngle. Defaults to false.

## MinAngle

`float MinAngle { get; set; }`

From -180 to 0 degrees.

## MaxAngle

`float MaxAngle { get; set; }`

From 0 to 180 degrees.

## UseMotor

`bool UseMotor { get; set; }`

Turns the joint at MotorSpeed. Defaults to false.

## MotorSpeed

`float MotorSpeed { get; set; }`

Degrees per second. A negative speed turns the other way.

## MotorTorque

`float MotorTorque { get; set; }`

The largest torque of the motor, in newton metres.

## See also

[Joint](Joint.md) · [Rigidbody](Rigidbody.md)
