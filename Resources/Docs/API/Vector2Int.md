# Vector2Int

**Namespace**  `Lightsteam`
**Inherits**  System.ValueType

Two integer coordinates, for example a cell of a grid. It works as a dictionary key. A script field of this type appears in the [Inspector](../Editor/Inspector.md#which-fields-appear).

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
var visited = new System.Collections.Generic.HashSet<Vector2Int>();
var cell = Vector2Int.FloorToInt(new Vector2(transform.Position.X, transform.Position.Z));
visited.Add(cell + Vector2Int.Right);
```

## Constructor

`Vector2Int(int X, int Y)`

Creates the value from the components in the order shown.

## X

`int X { get; init; }`

X component.

## Y

`int Y { get; init; }`

Y component.

## Zero

`static Vector2Int Zero { get; }`

Vector (0, 0).

## One

`static Vector2Int One { get; }`

Vector (1, 1).

## Up

`static Vector2Int Up { get; }`

Vector (0, 1).

## Down

`static Vector2Int Down { get; }`

Vector (0, -1).

## Left

`static Vector2Int Left { get; }`

Vector (-1, 0).

## Right

`static Vector2Int Right { get; }`

Vector (1, 0).

## Length

`float Length()`

Returns the Euclidean magnitude.

## LengthSquared

`long LengthSquared()`

Returns the exact squared magnitude.

## Distance

`static float Distance(Vector2Int a, Vector2Int b)`

Returns the straight-line distance between two points.

## Min

`static Vector2Int Min(Vector2Int a, Vector2Int b)`

Returns the smaller value of each component.

## Max

`static Vector2Int Max(Vector2Int a, Vector2Int b)`

Returns the larger value of each component.

## FloorToInt

`static Vector2Int FloorToInt(Vector2 v)`

Rounds each component down. Use it to find the grid cell of a position.

## CeilToInt

`static Vector2Int CeilToInt(Vector2 v)`

Rounds each component up.

## RoundToInt

`static Vector2Int RoundToInt(Vector2 v)`

Rounds each component to the nearest integer. A value halfway between two goes to the even one.

## Operators

`static implicit operator Vector2(Vector2Int v)`

`static explicit operator Vector3Int(Vector2Int v)`

`static Vector2Int operator +(Vector2Int a, Vector2Int b)`

`static Vector2Int operator -(Vector2Int a, Vector2Int b)`

`static Vector2Int operator -(Vector2Int a)`

`static Vector2Int operator *(Vector2Int a, int b)`

`static Vector2Int operator *(int b, Vector2Int a)`

`static bool operator !=(Vector2Int left, Vector2Int right)`

`static bool operator ==(Vector2Int left, Vector2Int right)`

Add or subtract corresponding coordinates, negate a vector, or multiply all coordinates by an integer. The value converts to Vector2 without a cast. A cast to Vector3Int sets Z to zero. Equality compares stored components.

## ToString

`string ToString()`

Returns a readable representation of the current value.

## GetHashCode

`int GetHashCode()`

Returns a hash for use in collections. It is unsuitable as a persistent asset ID.

## Equals

`bool Equals(object obj)`

`bool Equals(Vector2Int other)`

Tests value equality across the stored components.

## Deconstruct

`void Deconstruct(out int X, out int Y)`

Copies the stored components into the corresponding output parameters.

## See also

[Vector2](Vector2.md) · [Vector3Int](Vector3Int.md) · [Mathf](Mathf.md)
