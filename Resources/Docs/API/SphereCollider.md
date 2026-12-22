# SphereCollider

**Namespace**  `Lightsteam`
**Inherits**  [Collider](Collider.md)

A spherical query shape defined in local space. Nonuniform scale produces an ellipsoid. Newly created Ico Sphere and UV Sphere primitives include a fitted sphere.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
var sphere = gameObject.AddComponent<SphereCollider>();
sphere.Radius = 4;
sphere.IsTrigger = true;
```

## Constructor

`SphereCollider()`

Creates an unbound wrapper. Obtain an attached shape with `gameObject.AddComponent<SphereCollider>()` or `GetComponent<SphereCollider>()`.

## Center

`Vector3 Center { get; set; }`

Offset from the object origin in local scene units. Defaults to zero.

## Radius

`float Radius { get; set; }`

Positive local radius in scene units. Defaults to 0.5.

## See also

[Collider](Collider.md) · [Bounds](Bounds.md) · [Physics](Physics.md)
