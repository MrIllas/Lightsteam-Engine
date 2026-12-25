# Color

**Namespace**  `Lightsteam`
**Inherits**  System.ValueType

Red, green, blue and alpha channels. Alpha defaults to one. The constructor stores raw floats without clamping. A shader decides how to use alpha.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
var tint = new Color(1f, 0.6f, 0.2f);
gameObject.GetComponent<MeshRenderer>()?.Material?.SetColor("color", tint);
```

## Constructor

`Color(float R, float G, float B, float A = 1)`

Creates the value from the components in the order shown.

## R

`float R { get; init; }`

Red channel.

## G

`float G { get; init; }`

Green channel.

## B

`float B { get; init; }`

Blue channel.

## A

`float A { get; init; }`

Alpha channel.

## Red

`static Color Red { get; }`

Opaque red.

## Green

`static Color Green { get; }`

Opaque green.

## Blue

`static Color Blue { get; }`

Opaque blue.

## White

`static Color White { get; }`

Opaque white.

## Black

`static Color Black { get; }`

Opaque black.

## Clear

`static Color Clear { get; }`

Transparent black with all four channels at zero.

## Yellow

`static Color Yellow { get; }`

Opaque yellow.

## Cyan

`static Color Cyan { get; }`

Opaque cyan.

## Magenta

`static Color Magenta { get; }`

Opaque magenta.

## Gray

`static Color Gray { get; }`

Opaque gray with each color channel at 0.5.

## Lerp

`static Color Lerp(Color a, Color b, float t)`

Linearly blends each channel, including alpha, from `a` to `b`. Values of `t` outside zero through one extrapolate.

## FromHsv

`static Color FromHsv(float hue, float saturation, float value, float alpha = 1)`

Creates a color from hue, saturation and value, each from zero to one. Hue wraps around: 0 is red, 1/3 is green and 2/3 is blue.

## ToHsv

`void ToHsv(out float hue, out float saturation, out float value)`

Returns the hue, saturation and value of the color. Grays have a hue of zero.

## FromHex

`static Color FromHex(string hex)`

Reads `#RRGGBB` or `#RRGGBBAA`. The `#` is optional. Any other text, including the short form `#RGB`, throws `ArgumentException`. Null throws `ArgumentNullException`.

## ToHex

`string ToHex()`

Returns the color as `#RRGGBBAA`. Channels outside zero through one are clamped.

## Operators

`static implicit operator Vector4(Color c)`

`static implicit operator Color(Vector4 v)`

`static Color operator *(Color a, float b)`

`static Color operator *(float b, Color a)`

`static Color operator *(Color a, Color b)`

`static bool operator !=(Color left, Color right)`

`static bool operator ==(Color left, Color right)`

Color and Vector4 convert to each other without a cast. A product multiplies every channel, including alpha. Equality compares stored components.

## ToString

`string ToString()`

Returns a readable representation of the current value.

## GetHashCode

`int GetHashCode()`

Returns a hash for use in collections. It is unsuitable as a persistent asset ID.

## Equals

`bool Equals(object obj)`

`bool Equals(Color other)`

Tests value equality across the stored components.

## Deconstruct

`void Deconstruct(out float R, out float G, out float B, out float A)`

Copies the stored components into the corresponding output parameters.

## See also

[Vector4](Vector4.md) · [C# behaviours](../Scripting/Behaviours.md)
