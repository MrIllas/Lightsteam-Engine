# BoxCollider

**Namespace**  `Lightsteam`
**Inherits**  [Collider](Collider.md)

A local box. The box inherits the object's rotation, position and scale, including a different scale per axis. Newly created Cube primitives include a fitted box.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
var box = gameObject.AddComponent<BoxCollider>();
box.Size = new Vector3(3, 1, 2);
box.Center = Vector3.Up * 0.5f;
```

## Constructor

`BoxCollider()`

Creates an unbound wrapper. Obtain an attached shape with `gameObject.AddComponent<BoxCollider>()` or `GetComponent<BoxCollider>()`.

## Center

`Vector3 Center { get; set; }`

Offset from the object origin in local metres. Defaults to zero.

## Size

`Vector3 Size { get; set; }`

Positive local width, height and depth in metres. Each defaults to 1.

## See also

[Collider](Collider.md) · [Bounds](Bounds.md) · [Physics](Physics.md)
