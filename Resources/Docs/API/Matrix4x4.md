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

## Item

`float this[int row, int column] { get; }`

Returns one element. Indices go from 0 to 3. In a transform, column 3 holds the position. Other indices throw `ArgumentOutOfRangeException`.

## GetRow

`Vector4 GetRow(int row)`

Returns a row, from 0 to 3. Other indices throw `ArgumentOutOfRangeException`.

## GetColumn

`Vector4 GetColumn(int column)`

Returns a column, from 0 to 3. Other indices throw `ArgumentOutOfRangeException`.

## Determinant

`float Determinant { get; }`

Returns the determinant. Zero means that the matrix has no inverse. A negative value in a transform means that it mirrors.

## Position

`Vector3 Position { get; }`

Returns the translation of a transform matrix.

## Rotation

`Quaternion Rotation { get; }`

Returns the rotation of a transform matrix. Shear is left out.

## Scale

`Vector3 Scale { get; }`

Returns the scale of a transform matrix. If the matrix mirrors, X is negative, whichever axis was mirrored. `TRS` with `Position`, `Rotation` and `Scale` gives the same matrix unless it contains shear.

## Perspective

`static Matrix4x4 Perspective(float fieldOfView, float aspect, float near, float far)`

Returns a projection like [Camera.ProjectionMatrix](Camera.md#projectionmatrix). It looks along -Z, with clip depth from -1 to 1. `fieldOfView` is the vertical angle in degrees and `aspect` is width divided by height. An angle outside zero to 180, an aspect that is not positive or distances other than 0 < near < far throw `ArgumentOutOfRangeException`.

## Orthographic

`static Matrix4x4 Orthographic(float width, float height, float near, float far)`

Returns a projection without perspective for a view volume of the given size in metres. It looks along -Z, with clip depth from -1 to 1. A size that is not positive or a `near` that is not below `far` throws `ArgumentOutOfRangeException`.

## Operators

`static Matrix4x4 operator *(Matrix4x4 a, Matrix4x4 b)`

`static Vector4 operator *(Matrix4x4 m, Vector4 v)`

Compose matrices in right-to-left application order. A matrix times a vector transforms all four components. For a projection, use a W of one and then divide the result by its W.

## See also

[Transform](Transform.md) · [Vector4](Vector4.md) · [Quaternion](Quaternion.md) · [C# behaviours](../Scripting/Behaviours.md)
