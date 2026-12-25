# PrimitiveType

**Namespace**  `Lightsteam`
**Underlying type**  int

Selects the built-in mesh and collider for [GameObject.CreatePrimitive](GameObject.md#createprimitive). Built-in shapes are included in exported games automatically.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
var ball = GameObject.CreatePrimitive(PrimitiveType.UVSphere);
ball.transform.Position = Vector3.Up;
```

## Cube

`Cube = 0`

Gets a [BoxCollider](BoxCollider.md).

## Cylinder

`Cylinder = 1`

Gets a [MeshCollider](MeshCollider.md) with [Convex](MeshCollider.md#convex) on.

## IcoSphere

`IcoSphere = 2`

Gets a [SphereCollider](SphereCollider.md).

## Plane

`Plane = 3`

Gets a [MeshCollider](MeshCollider.md).

## Quad

`Quad = 4`

Gets a [MeshCollider](MeshCollider.md).

## UVSphere

`UVSphere = 5`

Gets a [SphereCollider](SphereCollider.md).

## See also

[GameObject](GameObject.md) · [Nodes and primitives](../Editor/Hierarchy.md#nodes-and-primitives)
