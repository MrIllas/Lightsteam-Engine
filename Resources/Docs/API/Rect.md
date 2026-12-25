# Rect

**Namespace**  `Lightsteam`
**Inherits**  System.ValueType

A rectangle with a corner and a size, for example in Game pixels. A script field of this type appears in the [Inspector](../Editor/Inspector.md#which-fields-appear).

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
var button = new Rect(20, 20, 160, 40);
if (button.Contains(Input.MousePosition) && Input.GetMouseButtonDown(MouseButton.Left))
    Debug.Log("Clicked");
```

## Constructor

`Rect(float X, float Y, float Width, float Height)`

`Rect(Vector2 position, Vector2 size)`

Creates a rectangle from its smallest corner and its size. Use nonnegative sizes.

## X

`float X { get; init; }`

Smallest X coordinate.

## Y

`float Y { get; init; }`

Smallest Y coordinate. In Game pixels this is the top edge.

## Width

`float Width { get; init; }`

Size along X.

## Height

`float Height { get; init; }`

Size along Y.

## Min

`Vector2 Min { get; }`

Corner with the smallest coordinates.

## Max

`Vector2 Max { get; }`

Corner with the largest coordinates.

## Size

`Vector2 Size { get; }`

Width and height.

## Center

`Vector2 Center { get; }`

Midpoint of the rectangle.

## FromMinMax

`static Rect FromMinMax(Vector2 min, Vector2 max)`

Creates a rectangle from its smallest and largest corner. Swapped corners give a negative size, and such a rectangle contains nothing.

## Contains

`bool Contains(Vector2 point)`

Returns true inside the rectangle. The `Min` edges count as inside and the `Max` edges do not, so a point belongs to only one of two neighbours.

## Intersects

`bool Intersects(Rect other)`

Returns true when the rectangles overlap. Touching edges do not count.

## Operators

`static bool operator !=(Rect left, Rect right)`

`static bool operator ==(Rect left, Rect right)`

Equality compares stored components.

## ToString

`string ToString()`

Returns a readable representation of the current value.

## GetHashCode

`int GetHashCode()`

Returns a hash for use in collections. It is unsuitable as a persistent asset ID.

## Equals

`bool Equals(object obj)`

`bool Equals(Rect other)`

Tests value equality across the stored components.

## Deconstruct

`void Deconstruct(out float X, out float Y, out float Width, out float Height)`

Copies the stored components into the corresponding output parameters.

## See also

[Vector2](Vector2.md) · [Input](Input.md) · [Bounds](Bounds.md)
