# Matrix4x4

**Namespace**  `Lightsteam`
**Inherits**  System.ValueType

A matrix for transforms, camera projection and gizmo drawing. Multiplication uses the engine's column-vector convention. In a product `A * B` the right-hand transform applies first. Use `Identity` for an unchanged transform.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
var matrix = Matrix4x4.TRS(Vector3.Up, Quaternion.Identity, new Vector3(2, 2, 2));
Vector3 point = matrix.TransformPoint(Vector3.Right);
```

## Identity

`static Matrix4x4 Identity { get; }`

Leaves points and orientations unchanged.

## Inverse

`Matrix4x4 Inverse { get; }`

Returns the inverse matrix. A singular matrix, such as a transform with zero scale on any axis, throws `InvalidOperationException`.

## Transpose

`Matrix4x4 Transpose { get; }`

Returns a matrix with rows and columns exchanged.

## TRS

`static Matrix4x4 TRS(Vector3 position, Quaternion rotation, Vector3 scale)`

Returns a matrix applying scale, then rotation and translation. A zero quaternion falls back to identity.

## TransformPoint

`Vector3 TransformPoint(Vector3 point)`

Returns the point after applying an affine matrix, including translation. For perspective projection use [Camera.WorldToScreenPoint](Camera.md#worldtoscreenpoint).

## TransformDirection

`Vector3 TransformDirection(Vector3 direction)`

Applies the linear part of this matrix, including scale and rotation, without translation. For rotation alone use [Transform.TransformDirection](Transform.md#transformdirection).

## Operators

`static Matrix4x4 operator *(Matrix4x4 a, Matrix4x4 b)`

Compose matrices in right-to-left application order.

## See also

[Quaternion](Quaternion.md) · [C# behaviours](../Scripting/Behaviours.md)
