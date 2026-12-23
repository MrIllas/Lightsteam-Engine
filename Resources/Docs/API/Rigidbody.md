# Rigidbody

**Namespace**  `Lightsteam`
**Inherits**  [Component](Component.md)

Moves its object with physics. Every collider on the object, and on children without a Rigidbody of their own, belongs to the same body. A child with its own Rigidbody moves independently. Colliders without a Rigidbody are static. Units are metres, kilograms, seconds and degrees.

Physics runs in fixed steps, 60 times per second. Apply forces in [FixedUpdate](Behaviour.md#fixedupdate). Writing the [Transform](Transform.md) of a body, or of one of its parents, teleports it. A teleported body does not push what is in between.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
var body = gameObject.AddComponent<Rigidbody>();
body.Mass = 5;
body.AddForce(Vector3.Up * 20, ForceMode.Impulse);
```

## Mass

`float Mass { get; set; }`

Kilograms. Greater than zero. Defaults to 1. The size and shape of the colliders decide how hard the body is to turn.

## LinearDamping

`float LinearDamping { get; set; }`

How quickly the body loses speed. Defaults to 0.

## AngularDamping

`float AngularDamping { get; set; }`

How quickly the body stops turning. Defaults to 0.05.

## UseGravity

`bool UseGravity { get; set; }`

Applies [Physics.Gravity](Physics.md#gravity). Defaults to true.

## IsKinematic

`bool IsKinematic { get; set; }`

A kinematic body ignores forces, gravity and collisions. It pushes other bodies when it moves with MovePosition or MoveRotation. A kinematic child follows its parent. Defaults to false.

## Interpolate

`bool Interpolate { get; set; }`

Smooths the visible motion between physics steps. Update and rendering see the smooth pose. FixedUpdate sees the exact pose. Defaults to true.

## ContinuousCollision

`bool ContinuousCollision { get; set; }`

Stops a fast body from passing through thin colliders. It costs more, so use it for projectiles and similar objects. Defaults to false.

## Constraints

`RigidbodyConstraints Constraints { get; set; }`

World axes that the body cannot move along or turn around. See [RigidbodyConstraints](RigidbodyConstraints.md).

## Velocity

`Vector3 Velocity { get; set; }`

Metres per second in world space. [Instantiate](Behaviour.md#instantiate) copies the current velocity. In Edit mode this is zero.

## AngularVelocity

`Vector3 AngularVelocity { get; set; }`

Degrees per second around the world axes.

## WorldCenterOfMass

`Vector3 WorldCenterOfMass { get; }`

The world position that the body turns around. The colliders decide where it is.

## IsSleeping

`bool IsSleeping { get; }`

True while a resting body is not simulated. A contact, a force or a new velocity wakes it.

## AddForce

`void AddForce(Vector3 force, ForceMode mode = ForceMode.Force)`

Pushes the body through its center of mass, in world space. See [ForceMode](ForceMode.md). Kinematic bodies ignore it.

## AddTorque

`void AddTorque(Vector3 torque, ForceMode mode = ForceMode.Force)`

Turns the body around a world axis. Force uses newton metres. Acceleration and VelocityChange use degrees.

## AddForceAtPosition

`void AddForceAtPosition(Vector3 force, Vector3 position, ForceMode mode = ForceMode.Force)`

Pushes the body at a world position, which can also turn it.

## MovePosition

`void MovePosition(Vector3 position)`

Moves a kinematic body to a world position during the next physics step. It pushes the bodies on its way.

## MoveRotation

`void MoveRotation(Quaternion rotation)`

Turns a kinematic body to a world rotation during the next physics step.

## Sleep

`void Sleep()`

Stops the body until something wakes it.

## WakeUp

`void WakeUp()`

Simulates a sleeping body again.

## GetPointVelocity

`Vector3 GetPointVelocity(Vector3 worldPoint)`

Returns the velocity of a world position that moves and turns with the body, in metres per second.

## See also

[Collider](Collider.md) · [ForceMode](ForceMode.md) · [Joint](Joint.md) · [CharacterController](CharacterController.md) · [Physics](Physics.md) · [Inspector](../Editor/Inspector.md#physics)
