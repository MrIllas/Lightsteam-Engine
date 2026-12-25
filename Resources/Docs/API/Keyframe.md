# Keyframe

**Namespace**  `Lightsteam`
**Inherits**  System.ValueType

One point of an [AnimationCurve](AnimationCurve.md). Tangents are slopes: the change in value per unit of time.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
var peak = new Keyframe(0.5f, 2f);
var jump = new AnimationCurve(new Keyframe(0, 0, 0, 8), peak, new Keyframe(1, 0, -8, 0));
```

## Constructor

`Keyframe(float Time, float Value, float InTangent = 0, float OutTangent = 0)`

Creates the value from the components in the order shown. Without tangents the curve is flat at the key.

## Time

`float Time { get; init; }`

Position along the curve.

## Value

`float Value { get; init; }`

Value at that time.

## InTangent

`float InTangent { get; init; }`

Slope when arriving from the previous key.

## OutTangent

`float OutTangent { get; init; }`

Slope when leaving toward the next key.

## Operators

`static bool operator !=(Keyframe left, Keyframe right)`

`static bool operator ==(Keyframe left, Keyframe right)`

Equality compares stored components.

## ToString

`string ToString()`

Returns a readable representation of the current value.

## GetHashCode

`int GetHashCode()`

Returns a hash for use in collections. It is unsuitable as a persistent asset ID.

## Equals

`bool Equals(object obj)`

`bool Equals(Keyframe other)`

Tests value equality across the stored components.

## Deconstruct

`void Deconstruct(out float Time, out float Value, out float InTangent, out float OutTangent)`

Copies the stored components into the corresponding output parameters.

## See also

[AnimationCurve](AnimationCurve.md)
