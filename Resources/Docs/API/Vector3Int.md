# Vector3Int

**Namespace**  `Lightsteam`
**Inherits**  System.ValueType

Three integer coordinates, for example a cell of a 3D grid. A script field of this type appears in the [Inspector](../Editor/Inspector.md#which-fields-appear).

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
var chunk = Vector3Int.FloorToInt(transform.Position / 16f);
Debug.Log($"Chunk {chunk.X}, {chunk.Y}, {chunk.Z}");
```

## Constructor

`Vector3Int(int X, int Y, int Z)`

Creates the value from the components in the order shown.

## X

`int X { get; init; }`

X component.

## Y

`int Y { get; init; }`

Y component.

## Z

`int Z { get; init; }`

Z component.

## Zero

`static Vector3Int Zero { get; }`

Vector (0, 0, 0).

## One

`static Vector3Int One { get; }`

Vector (1, 1, 1).

## Up

`static Vector3Int Up { get; }`

Vector (0, 1, 0).

## Down

`static Vector3Int Down { get; }`

Vector (0, -1, 0).

## Left

`static Vector3Int Left { get; }`

Vector (-1, 0, 0).

## Right

`static Vector3Int Right { get; }`

Vector (1, 0, 0).

## Forward

`static Vector3Int Forward { get; }`

Vector (0, 0, 1).

## Back

`static Vector3Int Back { get; }`

Vector (0, 0, -1).

## Length

`float Length()`

Returns the Euclidean magnitude.

## LengthSquared

`long LengthSquared()`

Returns the exact squared magnitude.

## Distance

`static float Distance(Vector3Int a, Vector3Int b)`

Returns the straight-line distance between two points.

## Min

`static Vector3Int Min(Vector3Int a, Vector3Int b)`

Returns the smaller value of each component.

## Max

`static Vector3Int Max(Vector3Int a, Vector3Int b)`

Returns the larger value of each component.

## FloorToInt

`static Vector3Int FloorToInt(Vector3 v)`

Rounds each component down. Use it to find the grid cell of a position.

## CeilToInt

`static Vector3Int CeilToInt(Vector3 v)`

Rounds each component up.

## RoundToInt

`static Vector3Int RoundToInt(Vector3 v)`

Rounds each component to the nearest integer. A value halfway between two goes to the even one.

## Operators

`static implicit operator Vector3(Vector3Int v)`

`static explicit operator Vector2Int(Vector3Int v)`

`static Vector3Int operator +(Vector3Int a, Vector3Int b)`

`static Vector3Int operator -(Vector3Int a, Vector3Int b)`

`static Vector3Int operator -(Vector3Int a)`

`static Vector3Int operator *(Vector3Int a, int b)`

`static Vector3Int operator *(int b, Vector3Int a)`

`static bool operator !=(Vector3Int left, Vector3Int right)`

`static bool operator ==(Vector3Int left, Vector3Int right)`

Add or subtract corresponding coordinates, negate a vector, or multiply all coordinates by an integer. The value converts to Vector3 without a cast. A cast to Vector2Int drops Z. Equality compares stored components.

## ToString

`string ToString()`

Returns a readable representation of the current value.

## GetHashCode

`int GetHashCode()`

Returns a hash for use in collections. It is unsuitable as a persistent asset ID.

## Equals

`bool Equals(object obj)`

`bool Equals(Vector3Int other)`

Tests value equality across the stored components.

## Deconstruct

`void Deconstruct(out int X, out int Y, out int Z)`

Copies the stored components into the corresponding output parameters.

## See also

[Vector3](Vector3.md) · [Vector2Int](Vector2Int.md) · [Mathf](Mathf.md)
