# FixedJoint

**Namespace**  `Lightsteam`
**Inherits**  [Joint](Joint.md)

Keeps two objects at the same distance and angle, as if they were glued together. Give it a [BreakForce](Joint.md#breakforce) to build things that fall apart.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
var glue = gameObject.AddComponent<FixedJoint>();
glue.ConnectedObject = GameObject.Find("Wall");
glue.BreakForce = 500;
```

## Constructor

`FixedJoint()`

Creates an unbound wrapper. Obtain an attached joint with `gameObject.AddComponent<FixedJoint>()` or `GetComponent<FixedJoint>()`.

## See also

[Joint](Joint.md) · [Rigidbody](Rigidbody.md)
