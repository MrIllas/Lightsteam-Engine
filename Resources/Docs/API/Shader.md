# Shader

**Namespace**  `Lightsteam`
**Inherits**  [Resource](Resource.md)

A compiled [HLSL shader](../Assets/Shaders.md). Use it to create a [Material](Material.md), list its properties or set values that many shaders share.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
var shader = Shader.Find("Lightsteam/Unlit");
if (shader != null)
    gameObject.GetComponent<MeshRenderer>().SharedMaterial = new Material(shader);
```

## Name

`string Name { get; }`

The name in the first line of the shader file.

## Properties

`ShaderProperty[] Properties { get; }`

The entries of the `Properties` block. See [ShaderProperty](ShaderProperty.md).

## Features

`string[] Features { get; }`

The [rendering features](../Assets/Shaders.md#material-roles-and-rendering-features) declared by the shader, such as `refraction` or `instanceColor`.

## Find

`static Shader Find(string name)`

Returns the shader with this name, or null. `Lightsteam/Lit` and `Lightsteam/Unlit` are always available. Add a custom shader that you only find by name to **Additional resources** in [Project Settings](../Editor/Project-Settings.md#build-settings).

## PropertyToID

`static int PropertyToID(string name)`

Returns a number for a property name. Keep it in a field when you set the property often. It stays the same until the application closes, so do not save it. A null or empty name, and an ID that did not come from this method, throw `ArgumentException`.

## Globals

A global value reaches every shader that declares the uniform without listing it in `Properties`. For example, declare `float windStrength;` in HLSL and set it from C#. A value set on a material wins over the global value. Global values reset when Play ends. Reading a value as another type throws `InvalidOperationException`, but float and int convert to each other.

```csharp
int wind = Shader.PropertyToID("windStrength");
Shader.SetGlobalFloat(wind, 0.5f);
Debug.Log(Shader.GetGlobalFloat("windStrength"));
```

## SetGlobalFloat

`static void SetGlobalFloat(string name, float value)`

`static void SetGlobalFloat(int nameID, float value)`

Sets a number for every shader that uses this global.

## GetGlobalFloat

`static float GetGlobalFloat(string name)`

`static float GetGlobalFloat(int nameID)`

Returns the global value, or 0 when it is not set.

## SetGlobalInt

`static void SetGlobalInt(string name, int value)`

`static void SetGlobalInt(int nameID, int value)`

Sets a whole number for every shader that uses this global.

## GetGlobalInt

`static int GetGlobalInt(string name)`

`static int GetGlobalInt(int nameID)`

Returns the global value, or 0 when it is not set.

## SetGlobalVector

`static void SetGlobalVector(string name, Vector4 value)`

`static void SetGlobalVector(int nameID, Vector4 value)`

Sets four numbers without color conversion.

## GetGlobalVector

`static Vector4 GetGlobalVector(string name)`

`static Vector4 GetGlobalVector(int nameID)`

Returns the global value, or a zero vector when it is not set.

## SetGlobalColor

`static void SetGlobalColor(string name, Color value)`

`static void SetGlobalColor(int nameID, Color value)`

Sets an sRGB color. The shaders receive linear RGB.

## GetGlobalColor

`static Color GetGlobalColor(string name)`

`static Color GetGlobalColor(int nameID)`

Returns the global value, or zero in every channel when it is not set.

## SetGlobalMatrix

`static void SetGlobalMatrix(string name, Matrix4x4 value)`

`static void SetGlobalMatrix(int nameID, Matrix4x4 value)`

Sets a `float4x4` uniform.

## GetGlobalMatrix

`static Matrix4x4 GetGlobalMatrix(string name)`

`static Matrix4x4 GetGlobalMatrix(int nameID)`

Returns the global value, or the identity matrix when it is not set.

## SetGlobalTexture

`static void SetGlobalTexture(string name, Texture value)`

`static void SetGlobalTexture(int nameID, Texture value)`

Sets a texture for every shader that uses this global. Null shows plain white.

## GetGlobalTexture

`static Texture GetGlobalTexture(string name)`

`static Texture GetGlobalTexture(int nameID)`

Returns the global value, or null when it is not set.

## See also

[Material](Material.md) · [ShaderProperty](ShaderProperty.md) · [Shaders](../Assets/Shaders.md)
