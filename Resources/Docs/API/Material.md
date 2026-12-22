# Material

**Namespace**  `Lightsteam`
**Inherits**  [Component](Component.md)

Access to the owner's runtime material. Supply the exact shader uniform name and type. Each component has private runtime values. Stop discards these edits.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
var surface = gameObject.GetComponent<Material>();
if (surface != null && surface.HasProperty("amount"))
    surface.SetFloat("amount", 0.5f);
```

## Constructor

`Material()`

The default constructor creates an unbound wrapper. Use gameObject.GetComponent<Material>() to access an attached component.

## ResourceId

`string ResourceId { get; }`

Returns the identifier of the bound material resource or an empty string when unassigned.

## Asset

`MaterialAsset Asset { get; set; }`

Gets or replaces the [MaterialAsset](MaterialAsset.md) supplying the shader and initial values. Assigning an asset initializes private values on this component. Assigning null clears the material.

## Properties

`string[] Properties { get; }`

Returns the current shader's uniform names. With no material assigned the array is empty.

## HasProperty

`bool HasProperty(string name)`

Returns true when the current shader exposes an exact match for `name`. Check the uniform type before choosing a getter or setter.

## GetFloat

`float GetFloat(string name)`

Returns the value of the named float uniform.

## GetInt

`int GetInt(string name)`

Returns the named integer uniform.

## GetBool

`bool GetBool(string name)`

Returns the named boolean uniform.

## GetVector2

`Vector2 GetVector2(string name)`

Returns the named two-channel uniform.

## GetVector3

`Vector3 GetVector3(string name)`

Returns the named three-channel uniform.

## GetVector

`Vector4 GetVector(string name)`

Returns the named four-channel uniform. A mismatched vector size raises `ArgumentException`.

## GetColor

`Color GetColor(string name)`

Reads a four-channel uniform in RGBA order.

## GetTexture

`Texture GetTexture(string name)`

Returns the texture bound to a named sampler, or null when the binding has no registered texture.

## SetFloat

`void SetFloat(string name, float value)`

Writes value to a float uniform.

## SetInt

`void SetInt(string name, int value)`

Writes value to an integer uniform.

## SetBool

`void SetBool(string name, bool value)`

Writes value to a boolean uniform.

## SetVector

`void SetVector(string name, Vector2 v)`

`void SetVector(string name, Vector3 v)`

`void SetVector(string name, Vector4 v)`

Writes the channels of v. The number of channels must match the shader vector type.

## SetColor

`void SetColor(string name, Color v)`

Writes the RGBA channels of v to a vec4 uniform.

## SetTexture

`void SetTexture(string name, Texture texture)`

Binds a texture to the named sampler. Null clears the resource ID.

## See also

[Texture](Texture.md) · [C# behaviours](../Scripting/Behaviours.md)
