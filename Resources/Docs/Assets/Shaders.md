# Shaders

A shader decides how a surface looks. Choose **New > Shader** in the [Library](../Editor/Library.md) to create a `.shader` file and edit it in the [Code Editor](../Editor/Code-Editor.md). Saving compiles the HLSL code for Vulkan.

Two shaders are built in. **Lightsteam/Lit** reacts to lights and is the default for new materials. Its properties are `color`, `albedo`, `specular`, `smoothness` and `emission`. **Lightsteam/Unlit** shows `color` and `albedo` without lighting.

## File layout

```hlsl
Shader "Custom/Glow"
{
    Properties
    {
        color ("Color", Color) = (1, 0.5, 0.2, 1)
        strength ("Strength", Range(0, 4)) = 1
        albedo ("Albedo", 2D) = "white"
    }
    Blend Off
    Cull Back
    ZWrite On

    HLSLPROGRAM
    #pragma vertex vert
    #pragma fragment frag
    #include "Lightsteam.hlsl"

    float4 color;
    float strength;
    Texture2D albedo;
    SamplerState sampler_albedo;

    struct Varyings
    {
        float4 position : SV_POSITION;
        float2 uv : TEXCOORD0;
    };

    Varyings vert(float3 position : POSITION, float2 uv : TEXCOORD0)
    {
        Varyings output;
        output.position = ObjectToClipPos(position);
        output.uv = uv;
        return output;
    }

    float4 frag(Varyings input) : SV_Target
    {
        return albedo.Sample(sampler_albedo, input.uv) * color * strength;
    }
    ENDHLSL
}
```

- The name after `Shader` is what materials and [Shader.Find](../API/Shader.md#find) use.
- Both `#pragma` lines are required. No other pragma is accepted.
- `Lightsteam.hlsl` is the only file you can include.
- Vertex inputs are `POSITION`, `NORMAL` and `TEXCOORD0`.
- A shader has one pass. The language is HLSL 2021.

The layout looks like a Unity shader, but `SubShader`, `Pass`, `Tags`, `LOD` and `CGPROGRAM` are errors. Put render states and `HLSLPROGRAM` directly inside `Shader`.

## Properties

A property appears in the Inspector of every material that uses the shader. Declare a variable with the same name and a matching type in the HLSL code.

| Property | HLSL type | Example |
| --- | --- | --- |
| `Float` | `float` | `width ("Width", Float) = 1` |
| `Range(min, max)` | `float` | `strength ("Strength", Range(0, 4)) = 1` |
| `Int` | `int` | `steps ("Steps", Int) = 3` |
| `[Toggle]` before Float or Int | `float` or `int` | `[Toggle] rim ("Rim", Float) = 0` |
| `Color` | `float4` | `color ("Color", Color) = (1, 1, 1, 1)` |
| `Vector` | `float4` | `wind ("Wind", Vector) = (1, 0, 0, 0)` |
| `2D` | `Texture2D` | `albedo ("Albedo", 2D) = "white"` |

Texture defaults are `"white"`, `"black"`, `"gray"` and `"bump"`. A texture named `albedo` uses a sampler named `sampler_albedo`. A shader can use up to 16 textures.

## Global values

A variable that is not listed in `Properties` can take its value from C#, through [Shader.SetGlobalFloat](../API/Shader.md#setglobalfloat) and the other `SetGlobal` methods. A value set on a material wins over the global value. Global values reset when Play ends.

## Render states

| State | Values | Default |
| --- | --- | --- |
| `Blend` | `Off`, `SrcAlpha OneMinusSrcAlpha`, `One OneMinusSrcAlpha`, `One One`, `SrcAlpha One`, `DstColor Zero` | `Off` |
| `Cull` | `Back`, `Front`, `Off` | `Back` |
| `ZWrite` | `On`, `Off` | `On` |

A [material](Materials.md#render-state) can override each state. Blended objects draw after opaque ones, farthest first.

For ordinary alpha transparency, write `Blend SrcAlpha OneMinusSrcAlpha` in the shader. The shorter name **Alpha** belongs to the material settings.

## Lightsteam.hlsl

| Function | Returns |
| --- | --- |
| `ObjectToClipPos(position)` | Screen position of a vertex. Use it for `SV_POSITION`. |
| `ObjectToWorldPos(position)`, `WorldToClipPos(position)` | The two halves of the step above. |
| `ObjectToWorldDir(direction)`, `ObjectToWorldNormal(normal)` | World directions. |
| `WorldSpaceViewDir(position)` | Direction from a world position to the camera. |
| `ShadeDiffuse(position, normal)` | Light from every lamp plus the ambient light. |
| `ShadeSpecular(position, normal, smoothness)` | Highlights from every lamp. |
| `GetAmbientLight()` | Ambient light of the scene. |
| `GetLightCount()`, `GetLight(index, position)` | A lamp with its `direction` toward the light and its `color` at that position. |

The lighting functions expect a world position and a world normal.

| Value | Contents |
| --- | --- |
| `_Time` | Seconds as (t / 20, t, t * 2, t * 3) |
| `_WorldSpaceCameraPos` | World position of the camera |
| `_ScreenParams` | Width and height of the view in pixels, then 1 + 1/width and 1 + 1/height |

During Play, `_Time` follows [WorldTime.Elapsed](../API/WorldTime.md#elapsed) and freezes during world or editor pause. A view uses up to 32 lights: directional lights first, then the nearest.

## Color

Lighting uses linear color. Color properties and color textures are converted from sRGB. For normal maps and masks, right-click the texture in the Library and turn on **Linear data (normal maps, masks)**.

## Errors

The [Console](../Editor/Console.md) shows compile errors with the line in the `.shader` file. Turn on its **Engine** button to see them. The last working version stays in use until you fix the error. An object whose shader is missing, or has never compiled, is magenta.

[Materials](Materials.md) · [Shader API](../API/Shader.md) · [Building games](../Building/Export.md)
