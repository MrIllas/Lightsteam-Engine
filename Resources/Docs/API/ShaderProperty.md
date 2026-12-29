# ShaderProperty

**Namespace**  `Lightsteam`
**Inherits**  System.ValueType

One entry in the `Properties` block of a shader. Get the list from [Shader.Properties](Shader.md#properties).

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
var shader = Shader.Find("Lightsteam/Lit");
foreach (var property in shader.Properties)
    Debug.Log($"{property.Label}: {property.Name} ({property.Type})");
```

## Constructor

`ShaderProperty(string Name, string Label, ShaderPropertyType Type, float Minimum, float Maximum, string Semantic)`

Creates a description. It does not add a property to a shader.

## Name

`string Name { get; init; }`

The name used in HLSL and in the property methods of [Material](Material.md).

## Semantic

`string Semantic { get; init; }`

The [material role](../Assets/Shaders.md#material-roles-and-rendering-features) such as `color`, `albedo` or `roughness`. An empty string indicates a shader-specific property.

## Label

`string Label { get; init; }`

The text shown in the Inspector.

## Type

`ShaderPropertyType Type { get; init; }`

The kind of value. See [ShaderPropertyType](ShaderPropertyType.md).

## Minimum

`float Minimum { get; init; }`

Lower slider limit. Applies to Range properties.

## Maximum

`float Maximum { get; init; }`

Upper slider limit. Applies to Range properties.

## Operators

`static bool operator !=(ShaderProperty left, ShaderProperty right)`

`static bool operator ==(ShaderProperty left, ShaderProperty right)`

Equality compares stored components.

## ToString

`string ToString()`

Returns a readable representation of the current value.

## GetHashCode

`int GetHashCode()`

Returns a hash for use in collections. It is unsuitable as a persistent asset ID.

## Equals

`bool Equals(object obj)`

`bool Equals(ShaderProperty other)`

Tests value equality across the stored components.

## Deconstruct

`void Deconstruct(out string Name, out string Label, out ShaderPropertyType Type, out float Minimum, out float Maximum, out string Semantic)`

Copies the stored components into the corresponding output parameters.

## See also

[Shader](Shader.md) · [ShaderPropertyType](ShaderPropertyType.md) · [Material](Material.md)
