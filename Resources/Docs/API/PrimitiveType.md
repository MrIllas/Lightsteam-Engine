# PrimitiveType

**Namespace**  `Lightsteam`
**Inherits**  System.Enum

Selects the built-in mesh and collider for [GameObject.CreatePrimitive](GameObject.md#createprimitive). Built-in shapes are included in exported games automatically.

## Example

```csharp
var ball = GameObject.CreatePrimitive(PrimitiveType.UVSphere);
ball.transform.Position = Vector3.Up;
```

## Cube

Cube uses a [BoxCollider](BoxCollider.md).

## Cylinder

Cylinder uses a [MeshCollider](MeshCollider.md) with [Convex](MeshCollider.md#convex) on.

## IcoSphere

IcoSphere uses a [SphereCollider](SphereCollider.md).

## Plane

Plane uses a [MeshCollider](MeshCollider.md).

## Quad

Quad uses a [MeshCollider](MeshCollider.md).

## UVSphere

UVSphere uses a [SphereCollider](SphereCollider.md).
