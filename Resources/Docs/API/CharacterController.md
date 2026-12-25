# CharacterController

**Namespace**  `Lightsteam`
**Inherits**  [Collider](Collider.md)

An upright capsule that scripts move with [Move](#move). It slides along walls, climbs steps and slopes and pushes dynamic bodies. It has no gravity of its own, so the script applies falling and jumping. Queries find it like any other collider, and it receives [collision and trigger callbacks](Behaviour.md#oncollisionenter). An object can have one controller, and a Rigidbody on the same object has no effect.

## Example

```csharp
using Lightsteam;

public sealed class Walker : Behaviour
{
    float fall;

    public override void WorldUpdate()
    {
        var controller = gameObject.GetComponent<CharacterController>();
        fall = controller.IsGrounded ? -1 : fall + Physics.Gravity.Y * WorldTime.DeltaTime;
        if (controller.IsGrounded && Input.GetKeyDown(Key.Space))
            fall = 5;
        var walk = transform.Forward * (Input.GetKey(Key.W) ? 4 : 0);
        controller.Move((walk + Vector3.Up * fall) * WorldTime.DeltaTime);
    }
}
```

## Center

`Vector3 Center { get; set; }`

Offset from the object origin in local metres. Defaults to zero.

## Radius

`float Radius { get; set; }`

Radius of the capsule in metres, from 0.01 to 1,000. Defaults to 0.5.

## Height

`float Height { get; set; }`

Total height in metres, including both caps, from 0.02 to 1,000. Defaults to 2.

## SlopeLimit

`float SlopeLimit { get; set; }`

The steepest slope the character can walk on, from 0 to 89 degrees. It slides down steeper ones. Defaults to 45.

## StepOffset

`float StepOffset { get; set; }`

The highest step the character can climb, from 0 to 1,000 metres. Defaults to 0.3.

## PushForce

`float PushForce { get; set; }`

The largest force that pushes dynamic bodies, in newtons. Zero or more. Defaults to 100.

## IsGrounded

`bool IsGrounded { get; }`

True when the last Move ended on ground that the character can walk on. Keep a small downward speed while grounded so the character stays on slopes and steps.

## Velocity

`Vector3 Velocity { get; }`

The speed that the last Move reached, in metres per second. It is lower than the requested speed when something blocks the way.

## Move

`void Move(Vector3 displacement)`

Moves by a world distance in metres and stops at obstacles. Multiply speeds by [WorldTime.DeltaTime](WorldTime.md). Writing the Transform teleports the character instead. While you edit, it throws `InvalidOperationException`.

## See also

[Collider](Collider.md) · [Rigidbody](Rigidbody.md) · [Physics](Physics.md) · [Behaviour](Behaviour.md)
