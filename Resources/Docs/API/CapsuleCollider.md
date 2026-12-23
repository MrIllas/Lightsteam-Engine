# CapsuleCollider

**Namespace**  `Lightsteam`
**Inherits**  [Collider](Collider.md)

A local cylinder with hemispherical ends. It keeps its round shape under an uneven scale. The scale along the length axis changes the height, and the larger of the other two scales changes the radius.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
var body = gameObject.AddComponent<CapsuleCollider>();
body.Radius = 0.3f;
body.Height = 1.8f;
body.Center = Vector3.Up * 0.9f;
```

## Constructor

`CapsuleCollider()`

Creates an unbound wrapper. Obtain an attached shape with `gameObject.AddComponent<CapsuleCollider>()` or `GetComponent<CapsuleCollider>()`.

## Center

`Vector3 Center { get; set; }`

Offset from the object origin in local metres. Defaults to zero.

## Radius

`float Radius { get; set; }`

Positive local radius of the cylinder and end caps. Defaults to 0.5 metres.

## Height

`float Height { get; set; }`

Positive total height in local metres, including both caps. Defaults to 2. A height at or below twice the radius produces a sphere.

## Direction

`int Direction { get; set; }`

Local length axis. Use 0 for X, 1 for Y or 2 for Z. The default is 1.

## See also

[Collider](Collider.md) · [Bounds](Bounds.md) · [Physics](Physics.md)
