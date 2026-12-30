# Transform

**Namespace**  `Lightsteam`
**Inherits**  [Component](Component.md)

Position, rotation and scale of a spatial node. Position and Rotation are world values. Local properties use the parent's space. Euler rotations use degrees. An Empty Node starts without a Transform and interrupts transform inheritance. A Spatial Node starts with a Transform. NaN or infinity throws `ArgumentException`.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
transform.Translate(Vector3.Right * WorldTime.DeltaTime);
transform.Rotate(Vector3.Up * 30f * WorldTime.DeltaTime);
```

## LocalToWorldMatrix

`Matrix4x4 LocalToWorldMatrix { get; }`

Transforms local points into world space, including ancestor transforms.

## WorldToLocalMatrix

`Matrix4x4 WorldToLocalMatrix { get; }`

Transforms world points into local space. A noninvertible transform throws `InvalidOperationException`.

## LocalPosition

`Vector3 LocalPosition { get; set; }`

Position relative to the parent in metres.

## Position

`Vector3 Position { get; set; }`

Position in world coordinates, in metres. Setting it throws `InvalidOperationException` when a parent has zero scale on any axis.

## LocalScale

`Vector3 LocalScale { get; set; }`

Per-axis size multiplier relative to the parent.

## EulerAngles

`Vector3 EulerAngles { get; set; }`

Local rotation in degrees. [Quaternion.Euler](Quaternion.md#euler) applies Z, then X, then Y. Read `LocalRotation` to get the quaternion directly.

## LocalRotation

`Quaternion LocalRotation { get; set; }`

Local orientation as an XYZW quaternion. An all-zero quaternion throws `InvalidOperationException`. Use [Quaternion.Identity](Quaternion.md#identity) for no rotation.

## Rotation

`Quaternion Rotation { get; set; }`

World orientation as an XYZW quaternion. An all-zero quaternion throws `InvalidOperationException`. Use [Quaternion.Identity](Quaternion.md#identity) for no rotation.

## WorldScale

`Vector3 WorldScale { get; }`

Scale along the local axes, including ancestor scale. Shear from rotated children of a stretched parent is left out.

## Forward

`Vector3 Forward { get; }`

World direction of the local +Z axis. This matches [Camera.Forward](Camera.md#forward).

## Right

`Vector3 Right { get; }`

World direction of the local +X axis.

## Up

`Vector3 Up { get; }`

World direction of the local +Y axis.

## Translate

`void Translate(Vector3 delta)`

`void Translate(Vector3 delta, Space relativeTo)`

Adds delta in world space. With `Space.Self`, delta follows the local axes. Its length stays in metres and ignores scale. Multiply velocity by WorldTime.DeltaTime before calling.

## Rotate

`void Rotate(Vector3 degrees)`

`void Rotate(Vector3 degrees, Space relativeTo)`

Without a space, adds to the local Euler angles in degrees. This is fine for a turn on one axis. For an object that is already tilted, choose a [Space](Space.md). `Space.Self` turns around its own axes and `Space.World` around the world axes.

## TransformPoint

`Vector3 TransformPoint(Vector3 point)`

Converts a local point to world space, including translation, rotation, scale and parent transforms.

## InverseTransformPoint

`Vector3 InverseTransformPoint(Vector3 point)`

Converts a world point to local space. A noninvertible transform throws `InvalidOperationException`.

## TransformDirection

`Vector3 TransformDirection(Vector3 direction)`

Rotates a local direction into world space. Translation and scale have no effect.

## InverseTransformDirection

`Vector3 InverseTransformDirection(Vector3 direction)`

Rotates a world direction into local space. Translation and scale have no effect.

## TransformVector

`Vector3 TransformVector(Vector3 vector)`

Converts a local offset to world space, including rotation and scale but not translation.

## InverseTransformVector

`Vector3 InverseTransformVector(Vector3 vector)`

Converts a world offset to local space, including rotation and scale but not translation. A noninvertible transform throws `InvalidOperationException`.

## LookAt

`void LookAt(Vector3 target)`

`void LookAt(Vector3 target, Vector3 upwards)`

Rotates local +Z toward a world-space target, with an optional world up hint. The default hint is `Vector3.Up`. A target at the object position leaves rotation unchanged.

## RotateAround

`void RotateAround(Vector3 point, Vector3 axis, float degrees)`

Rotates the position and orientation around the world-space line through `point` along `axis`. A zero axis leaves both unchanged.

## See also

[Space](Space.md) · [Vector3](Vector3.md) · [Quaternion](Quaternion.md) · [Matrix4x4](Matrix4x4.md) · [C# behaviours](../Scripting/Behaviours.md)
