# Plane

**Namespace**  `Lightsteam`
**Inherits**  System.ValueType

An infinite flat surface. A point is on the plane when `Dot(Normal, point) + Distance` is zero. For the built-in mesh, see [PrimitiveType.Plane](PrimitiveType.md#plane).

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
var ground = new Plane(Vector3.Up, Vector3.Zero);
var ray = Camera.Main.ScreenPointToRay(Input.MousePosition);
if (ground.IntersectRay(ray, out float distance))
    transform.Position = ray.GetPoint(distance);
```

## Constructor

`Plane(Vector3 normal, float distance)`

`Plane(Vector3 normal, Vector3 point)`

`Plane(Vector3 a, Vector3 b, Vector3 c)`

Creates a plane from a normal and distance, from a normal and any point on it, or through three points. The normal can have any length and is normalized. With three points it follows `Cross(b - a, c - a)`. A zero normal or three points on one line give a plane that nothing hits.

## Normal

`Vector3 Normal { get; }`

Unit direction that the front of the plane faces.

## Distance

`float Distance { get; }`

Distance in metres from the plane to the origin. It is positive when the origin is in front.

## GetDistanceToPoint

`float GetDistanceToPoint(Vector3 point)`

Returns the distance in metres to a point. It is negative behind the plane.

## GetSide

`bool GetSide(Vector3 point)`

Returns true when the point is in front of the plane.

## ClosestPoint

`Vector3 ClosestPoint(Vector3 point)`

Returns the point on the plane nearest to the supplied one.

## Flipped

`Plane Flipped()`

Returns the same plane facing the other way.

## IntersectRay

`bool IntersectRay(Ray ray)`

`bool IntersectRay(Ray ray, out float distance)`

Returns true when the ray meets the plane from either side. The distance is in metres and is zero for a miss. A ray that is parallel to the plane or points away from it misses.

## Operators

`static bool operator !=(Plane left, Plane right)`

`static bool operator ==(Plane left, Plane right)`

Equality compares stored components.

## ToString

`string ToString()`

Returns a readable representation of the current value.

## GetHashCode

`int GetHashCode()`

Returns a hash for use in collections. It is unsuitable as a persistent asset ID.

## Equals

`bool Equals(object obj)`

`bool Equals(Plane other)`

Tests value equality across the stored components.

## See also

[Ray](Ray.md) · [Bounds](Bounds.md) · [Camera](Camera.md) · [Vector3](Vector3.md)
