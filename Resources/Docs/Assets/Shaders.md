# Shaders

A shader decides how a surface looks. **Library > New > Shader** creates a `.shader` file. Edit it in [Code Editor](../Editor/Code-Editor.md). Lightsteam compiles HLSL to SPIR-V for Vulkan.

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

A shader has one pass. DXC compiles both entry points as HLSL 2021. The engine provides the built-in include shown above. Custom include files are unavailable. Put render states and `HLSLPROGRAM` directly inside `Shader`. Vertex inputs are `POSITION`, `NORMAL` and `TEXCOORD0`.

## Properties

Each entry has a name, a label, a type and a default. The types are `Float`, `Range(min, max)`, `Int`, `Color`, `Vector` and `2D`. Write `[Toggle]` before a `Float` or `Int` for a checkbox. Texture defaults are `"white"`, `"black"`, `"gray"` and `"bump"`. Declare a variable with the same name in the HLSL code. A shader can use up to 16 textures. A texture named `albedo` uses a sampler named `sampler_albedo`.

## Global values

A user uniform that is not listed in `Properties` takes its value from [Shader.SetGlobalFloat](../API/Shader.md#setglobalfloat), `SetGlobalColor` and the other `SetGlobal` methods in C#. A value set on a material wins over the global value. Global values reset when Play ends.

## Render states

- `Blend`: `Off`, `SrcAlpha OneMinusSrcAlpha`, `One OneMinusSrcAlpha`, `One One`, `SrcAlpha One` or `DstColor Zero`.
- `Cull`: `Back`, `Front` or `Off`.
- `ZWrite`: `On` or `Off`.

A [material](Materials.md) can override each state. Blended objects draw after opaque ones, farthest first.

## Lightsteam.hlsl

- Positions and directions: `ObjectToClipPos`, `ObjectToWorldPos`, `WorldToClipPos`, `ObjectToWorldDir`, `ObjectToWorldNormal`, `WorldSpaceViewDir`.
- Lighting: `ShadeDiffuse(position, normal)`, `ShadeSpecular(position, normal, smoothness)`, `GetAmbientLight()`, `GetLightCount()` and `GetLight(index, position)`.
- Values: `_Time` (t / 20, t, t * 2, t * 3), `_WorldSpaceCameraPos` and `_ScreenParams`.

Time follows scaled game time in Play and freezes on pause. A view uses up to 32 lights, directional lights first and then the nearest.

## Color

Lighting uses linear color. Color properties and color textures are converted from sRGB. For normal maps and masks, right-click the texture in the Library and turn on **Linear data (normal maps, masks)**.

## Errors

The [Console](../Editor/Console.md) shows compile errors with the line in the `.shader` file. The last working version stays in use until you fix the error. An object whose shader is missing, or has never compiled, is magenta.

[Materials](Materials.md) · [Building games](../Building/Export.md)
