# Shader

**Namespace**  `Lightsteam`
**Inherits**  [Resource](Resource.md)

A compiled [HLSL shader](../Assets/Shaders.md). Use it to construct a [Material](Material.md) or inspect its available inputs.

## Find

`static Shader Find(string name)` searches by the declared shader name and returns null if missing. Built-ins include `Lightsteam/Lit` and `Lightsteam/Unlit`. Include custom shaders referenced only by name in your game build.

```csharp
var shader = Shader.Find("Lightsteam/Unlit");
if (shader != null)
    gameObject.GetComponent<MeshRenderer>().SharedMaterial = new Material(shader);
```

## Name

`string Name { get; }` returns the name declared in the Shader header.

## Properties

`ShaderProperty[] Properties { get; }` lists the exposed properties. Each entry has a Name, Label and Type. ShaderPropertyType values are Float, Range, Int, Toggle, Color, Vector and Texture. Range entries also supply Minimum and Maximum.

## PropertyToID

`static int PropertyToID(string name)` returns a process-local identifier. Cache it for repeated calls. Never save the number in a project. All global accessors and material property methods also accept an `int nameID` in place of the name.

## Globals

Declare a uniform in HLSL outside the Properties list, for example `float windStrength;`, and use it in the shader. All shaders using that name can share a value. A material override takes precedence, and listed properties have their own defaults. Globals reset when Play ends. Unset getters return zero, an identity matrix or null for a texture.

```csharp
int wind = Shader.PropertyToID("windStrength");
Shader.SetGlobalFloat(wind, 0.5f);
Debug.Log(Shader.GetGlobalFloat("windStrength"));
```

## SetGlobalFloat

`static void SetGlobalFloat(string name, float value)`

Sets a scalar, including a Range value for shaders that use this global.

## GetGlobalFloat

`static float GetGlobalFloat(string name)`

Returns the global value as `float`.

## SetGlobalInt

`static void SetGlobalInt(string name, int value)`

Sets an integer or a numeric toggle for shaders that use this global.

## GetGlobalInt

`static int GetGlobalInt(string name)`

Returns the global value as `int`.

## SetGlobalVector

`static void SetGlobalVector(string name, Vector4 value)`

Sets four raw components without color conversion for shaders that use this global.

## GetGlobalVector

`static Vector4 GetGlobalVector(string name)`

Returns the global value as `Vector4`.

## SetGlobalColor

`static void SetGlobalColor(string name, Color value)`

Sets an sRGB color, converted to linear RGB for shading for shaders that use this global.

## GetGlobalColor

`static Color GetGlobalColor(string name)`

Returns the global value as `Color`.

## SetGlobalMatrix

`static void SetGlobalMatrix(string name, Matrix4x4 value)`

Sets a runtime matrix for a float4x4 uniform for shaders that use this global.

## GetGlobalMatrix

`static Matrix4x4 GetGlobalMatrix(string name)`

Returns the global value as `Matrix4x4`.

## SetGlobalTexture

`static void SetGlobalTexture(string name, Texture value)`

Sets a texture reference for shaders that use this global.

## GetGlobalTexture

`static Texture GetGlobalTexture(string name)`

Returns the global value as `Texture`. Built-in fallback textures have no registered asset and return null.
