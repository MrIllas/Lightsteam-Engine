# SliderJoint

**Namespace**  `Lightsteam`
**Inherits**  [Joint](Joint.md)

Moves along one axis without turning, like a drawer or an elevator. Distances are in metres from the starting position.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
var lift = gameObject.AddComponent<SliderJoint>();
lift.Axis = Vector3.Up;
lift.UseLimits = true;
lift.MaxDistance = 4;
lift.UseMotor = true;
lift.MotorSpeed = 1.5f;
lift.MotorForce = 5000;
```

## Axis

`Vector3 Axis { get; set; }`

The axis in local space. Defaults to X. Zero is not allowed.

## UseLimits

`bool UseLimits { get; set; }`

Keeps the distance between MinDistance and MaxDistance. Defaults to false.

## MinDistance

`float MinDistance { get; set; }`

Zero or less.

## MaxDistance

`float MaxDistance { get; set; }`

Zero or more.

## UseMotor

`bool UseMotor { get; set; }`

Moves the joint at MotorSpeed. Defaults to false.

## MotorSpeed

`float MotorSpeed { get; set; }`

Metres per second. A negative speed moves the other way.

## MotorForce

`float MotorForce { get; set; }`

The largest force of the motor, in newtons.

## See also

[Joint](Joint.md) · [Rigidbody](Rigidbody.md)
