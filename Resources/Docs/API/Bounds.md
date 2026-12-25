# Bounds

**Namespace**  `Lightsteam`
**Inherits**  System.ValueType

An axis-aligned box. Use a common coordinate space for every point, ray or box you compare. Mesh and collider bounds are in world space.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
var area = new Bounds(Vector3.Zero, new Vector3(20, 4, 20));
if (area.Contains(transform.Position)) Debug.Log("Inside area");
```

## Constructor

`Bounds(Vector3 Center, Vector3 Size)`

Creates a box with a center point and full dimensions in metres. Use nonnegative sizes.

## Center

`Vector3 Center { get; init; }`

Midpoint between Min and Max.

## Size

`Vector3 Size { get; init; }`

Full width, height and depth along the coordinate axes.

## Extents

`Vector3 Extents { get; }`

Half the size on each axis.

## Min

`Vector3 Min { get; }`

Corner at Center minus Extents.

## Max

`Vector3 Max { get; }`

Corner at Center plus Extents.

## Contains

`bool Contains(Vector3 point)`

Returns true inside the box or on its boundary.

## Intersects

`bool Intersects(Bounds other)`

Returns true when the two boxes touch or overlap.

## IntersectRay

`bool IntersectRay(Ray ray)`

`bool IntersectRay(Ray ray, out float distance)`

Returns true when a nonzero ray intersects the box. The optional distance is in metres and is zero for a miss or an origin already inside.

## Operators

`static bool operator !=(Bounds left, Bounds right)`

`static bool operator ==(Bounds left, Bounds right)`

Equality compares stored components.

## ToString

`string ToString()`

Returns a readable representation of the current value.

## GetHashCode

`int GetHashCode()`

Returns a hash for use in collections. It is unsuitable as a persistent asset ID.

## Equals

`bool Equals(object obj)`

`bool Equals(Bounds other)`

Tests value equality across the stored components.

## Deconstruct

`void Deconstruct(out Vector3 Center, out Vector3 Size)`

Copies the stored components into the corresponding output parameters.

## See also

[Ray](Ray.md) · [MeshRenderer](MeshRenderer.md) · [Collider](Collider.md) · [Camera](Camera.md)
