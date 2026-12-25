# Ray

**Namespace**  `Lightsteam`
**Inherits**  System.ValueType

A world-space half-line for picking and distance queries. Use [Camera.ScreenPointToRay](Camera.md#screenpointtoray) to aim through a Game pixel.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
var ray = new Ray(transform.Position, transform.Forward);
Debug.DrawLine(ray.Origin, ray.GetPoint(10), Color.Green);
```

## Constructor

`Ray(Vector3 origin, Vector3 direction)`

Stores the origin and normalizes the direction. A zero direction produces no hits.

## Origin

`Vector3 Origin { get; }`

Starting point in world coordinates.

## Direction

`Vector3 Direction { get; }`

Unit direction for a valid ray.

## GetPoint

`Vector3 GetPoint(float distance)`

Returns the point at the specified distance in metres. Negative distances extend behind the origin.

## Operators

`static bool operator !=(Ray left, Ray right)`

`static bool operator ==(Ray left, Ray right)`

Equality compares stored components.

## ToString

`string ToString()`

Returns a readable representation of the current value.

## GetHashCode

`int GetHashCode()`

Returns a hash for use in collections. It is unsuitable as a persistent asset ID.

## Equals

`bool Equals(object obj)`

`bool Equals(Ray other)`

Tests value equality across the stored components.

## See also

[Physics](Physics.md) · [RaycastHit](RaycastHit.md) · [Bounds](Bounds.md) · [Camera](Camera.md)
