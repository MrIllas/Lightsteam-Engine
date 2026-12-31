# Shaders

A shader decides how a surface looks. Choose **New > Shader** in the [Library](../Editor/Library.md) to create a `.shader` file and edit it in the [Code Editor](../Editor/Code-Editor.md). Saving compiles the HLSL code for Vulkan.

Choose **Surface** to start with a short Lambert shader. Create a [material](Materials.md), select your shader and assign it to a mesh. Rotate a directional light to check the response. The example below replaces Lambert shading with two bands.

## Rendering package

Open **Packages > Rendering** in the Library. Double-click a file to inspect it. Right-click a material shader, template or shared helper and choose **Create editable copy in Assets...** to fork it. Shader copies get a new `Custom/` name and keep their rendering features. Edit the copy and save to recompile. When you fork a helper, update your shader's include to point to your copy. Keep the name `Lightsteam.hlsl` reserved for the shared library. Pipeline internals are available for inspection only. The engine refreshes the read-only files when a project opens.

| Folder | Contents |
| --- | --- |
| `Shaders` | All ten material shaders |
| `Examples` | Wind Garden, Solar Dissolve and Kiln Glaze, the three original shaders in the Shader Museum lab |
| `Templates` | Surface, vertex and fragment, water, fullscreen and compute generator starting points |
| `ShaderLibrary` | Shared helpers and optional standard material inputs |
| `Internal` | Generated stages, skinning, light clustering, post effects and engine passes |
| `Rasterized`, `RayTracing`, `Polyx` | Player feature settings and pipeline-specific programs such as ray lighting and texel splatting |

All three pipelines use Forward+. Rasterized supplies the common lighting and fallback paths. Ray-tracing uses hardware queries where available. Polyx handles pixel presentation and texel splatting independently of the material shader. A game build includes compiled programs for the selected pipeline. The editor package stays with the engine.

In the Vault's **Shader Museum** scene, press **G** in Play to visit the shader lab. The ten pairs in the gallery compare the engine materials with project copies. The three lab exhibits use original shaders. You can also copy them directly from **Examples**.

### Finding helpers

Include `"Lightsteam.hlsl"` for the public library. Press **F12** on a helper name or type a prefix to see matching functions in the Code Editor. The API panel lists signatures. For smaller includes use package-relative paths such as `#include "ShaderLibrary/Math.hlsl"`. Generated surface programs need the umbrella or `ShaderLibrary/Surface.hlsl`. Put project helpers in `.hlsli` or `.hlsl` files next to your shader. Saving an include refreshes loaded shaders that depend on it.

Include your edited module **before** the umbrella or any file that loads that module. The copy keeps the original module guard to replace its definitions. A late copy reports a compile error. After copying `Stylized.hlsl` to `MyStyle.hlsl`, use this order.

```hlsl
#include "MyStyle.hlsl"
#include "Lightsteam.hlsl"
```

| Task | Start with |
| --- | --- |
| Read lights and shadows | `GetMainLight`, `GetLightCount`, `GetLight`, `GetUnshadowedLightColor` |
| Build a material | `SampleNormalWS`, `DefaultPBRSurface`, `ShadePBR`, `ShadeLit` |
| Make bands and highlights | `DefaultCelSettings`, `ShadeCel`, `FilteredLightRamp` |
| Evaluate indirect light | `GetIndirectDiffuse`, `SampleReflection` |
| Work with screen space | `LinearEyeDepth`, `SampleSceneDepth`, `SoftIntersection` |

Ember can find a helper with `code_list` using its exact name, inspect it with `read_code` and fork a shader with `create_shader`. Supply a new path in Assets and a matching `package` path such as `Packages/Rendering/Shaders/Cel.shader`.

## Surface shaders

The **Surface** and **Unlit surface** templates supply the vertex and fragment stages. Write one function that returns the linear color and alpha of a pixel. In this example `clip` cuts holes in the surface wherever the texture is more transparent than the cutoff.

```hlsl
Shader "Custom/TwoBand"
{
	Properties
	{
		tint ("Tint", Color) = (1, 1, 1, 1)
		albedo ("Albedo", 2D) = "white"
		cutoff ("Alpha cutoff", Range(0, 1)) = 0
	}

	HLSLPROGRAM
	#pragma surface Shade
	#include "Lightsteam.hlsl"

	float4 tint;
	float cutoff;
	Texture2D albedo;
	SamplerState sampler_albedo;

	float4 Shade(SurfaceInput input, LightingContext context)
	{
		float4 base = albedo.Sample(sampler_albedo, input.uv) * tint;
		clip(base.a - cutoff);
		float3 lighting = GetIndirectDiffuse(context);
		for (int i = 0; i < GetLightCount(context); i++)
		{
			LightSample light = GetLight(i, context);
			float band = step(0.5, dot(context.normalWS, light.direction));
			lighting += band * light.color;
		}
		return float4(base.rgb * lighting, base.a);
	}
	ENDHLSL
}
```

`SurfaceInput` supplies `uv`, `uv1`, vertex `color`, raster `position`, world position `positionWS`, normal `normalWS` and tangent `tangentWS`. The context supplies a normalized `normalWS` that faces the correct side for two-sided meshes, the direction toward the viewer `viewWS` and a light list for that pixel. For a normal map, declare `inout LightingContext context` and assign `context.normalWS` before shading.

To animate the mesh, add a deformation function inside `HLSLPROGRAM` after the include. The engine passes time in seconds. Use that parameter so motion can evaluate both the current and previous position.

```hlsl
#pragma deform Wind
#pragma bounds 0.1
void Wind(inout SurfaceVertex vertex, float time)
{
	vertex.position.x += 0.1 * saturate(vertex.uv.y) * sin(time + vertex.position.z);
}
```

Use `#pragma bounds` to declare the maximum displacement along any axis in local mesh units.
Include the full range of script and material overrides. The renderer expands the visible
bounds before camera and shadow culling. A surface with `#pragma deform` and no declared
bound skips frustum rejection. Explicit vertex shaders that move vertices should declare
their own bounds. Physics keeps the original mesh.

The compiler generates depth, motion, selection and normal capture programs alongside the color program. Shadows use the depth program by default. Each shares the vertex function and the surface's `clip` tests. Compiling a program does not enable a camera effect.

Surface shaders and the mesh template also get an instanced color program. The renderer can group up to 64 consecutive opaque draws with the same mesh, material and winding. To override a tint per instance, mark the property with `[BaseColor]`, declare `#pragma feature instanceColor` and use `GetInstanceColor` when you sample it. The override includes alpha. Other property overrides, skinned meshes and transparent objects use individual draws.

### Custom mesh passes

Choose the vertex and fragment template and keep `#pragma mesh` to generate the same passes for an explicit vertex and fragment pair. See `Examples/KilnGlaze.shader` for a working example.

- Return a `Varyings` structure from the vertex function. Take a `SurfaceVertex`, a `uint` vertex ID and a `float` time. Supply `position` in clip space, `world` and `normal` in world space, and `uv`. Use the supplied time for movement so motion vectors can replay the previous frame.
- Return scene-linear RGBA from the fragment function. Use `clip` for holes. To capture a normal map, take `inout Varyings` and write the final world normal to `normal`. The engine handles exposure, fog and Polyx wall reveal.
- For a raw vertex and fragment pair, omit `#pragma mesh`. You own the auxiliary passes, coverage, motion and output encoding. Use this route for non-mesh inputs.

For a different fragment function in a particular pass, add `#pragma depth Name`, `#pragma shadow Name`, `#pragma motion Name`, `#pragma selection Name` or `#pragma capture Name`. The named function takes the vertex output and must handle its own coverage.

| Pass | Fragment output |
|---|---|
| Depth and shadow | Use `void` with `clip` to keep raster depth. To replace depth, return a `float` with `SV_Depth`. These passes have no color attachment and reject `SV_Target`. |
| Motion | Return a `float4` with `SV_Target` and put UV displacement in RG. |
| Selection | Return `SelectionMask(input.position.z)` as a `float4` with `SV_Target`. |
| Capture | Return `CaptureMask(normalWS, alpha)` as a `float4` with `SV_Target`. Pass a unit world normal. This maps the normal into RGB for normal captures and stores the owning object's style during intact ink rendering. |

The generated selection pass follows the surface's deformation and `clip` calls. If you write a `#pragma selection` override, repeat the same coverage test and return `SelectionMask(input.position.z)` as the entire target color. This helper writes the Scene outline and depth mask or the exact object ID for visual picking. Tinting or blending the result can select the wrong object. In a vertex and fragment shader, add `#pragma lighting` and include `Lightsteam.hlsl` to use the helper.

Polyx accepts the same material shaders as Rasterized and Ray-tracing. A custom vertex/fragment shader can
participate in [texel splatting](../API/Camera.md#texelsplatting) on a static opaque mesh that
writes depth. The actual forward shader supplies color and cutouts in the camera view.
The grid and splats work without any Polyx-specific code.

For screen-space cutouts such as ordered dithering, use `GetLogicalPixel(input.position.xy)` or `GetScreenUV(input.position.xy)`. The picking pass renders just the clicked pixel. These functions recover its coordinates in the original viewport.

### Water surface

Choose **Water surface** in the shader template list and assign its material to a subdivided plane lying in local XZ with Y pointing up. Start with about eight edges per wavelength. Set **Wave height** to zero to check the silhouette, then raise it and adjust **Wave speed**. The `Waves` function displaces vertices and calculates normals from the slopes of two crossing waves. The same deformation runs in each generated pass.

The shader reads lights through `GetLight`, samples the camera environment with `SampleReflection` and increases reflection toward grazing angles with a Fresnel term. A directional light makes the glints visible. **Water tint and opacity** controls transparency. When scene color is available, **Refraction** warps a snapshot of the opaque background. **Shore fade** softens contact with the shore in metres. Without a color snapshot, the water uses alpha blending. Depth writes stay off.

### Transparent scene inputs

Use these helpers in a transparent fragment or surface shader. The renderer looks at the compiled shader and copies only the inputs used by visible transparent draws. A uniform set to zero can leave a read in the compiled program. Remove the read for a variant that avoids the copy.

```hlsl
float4 Shade(SurfaceInput input, LightingContext context)
{
    float2 uv = GetScreenUV(input.position.xy);
    float3 glass = float3(0.6, 0.9, 1);
    if (HasSceneColor()) glass *= SampleSceneColor(uv).rgb;
    return float4(glass, 0.6 * SoftIntersection(input.position, 0.15));
}
```

- `SampleSceneColor(uv)` reads linear RGBA after the sky, opaque surfaces and projected markings. It excludes other transparent draws. The fallback is zero.
- `SampleSceneDepth(uv)` returns device depth. Use `LinearEyeDepth` for metres or `ReconstructWorldPosition(uv, depth)` for a world point. The fallback is 1. Check `HasSceneDepth()` to distinguish missing depth from the far plane.
- `SoftIntersection(input.position, metres)` returns a fade from 0 to 1. Missing depth or a nonpositive distance returns 1.
- `GetAmbientOcclusion(context)` gives visibility for indirect light. The shared indirect helpers already account for it. Avoid multiplying the final color by occlusion.
- Surface passes apply height fog automatically. For a refracted background that already includes fog, define `LS_CUSTOM_FOG` before including the library and call `ApplyHeightFog(rgb, positionWS)` only on the new contribution. Explicit fragment shaders can call it directly.

### Project a marking

Assign **Lightsteam/Decal** to a centered unit cube and use an RGBA **Decal** texture. Position the cube so it intersects the opaque surface. Scale X and Z for the footprint, keep Y shallow and rotate the local Y axis toward the surface normal. Keep alpha blending enabled. Use **Reject grazing surfaces** to avoid stretching up nearby walls. Adjust [sorting layer and order](../API/MeshRenderer.md#transparent-ordering) to layer several markings. Equal values preserve scene order.

The mark uses the receiver's mesh normals, shadow settings, indirect lighting and local reflections. Add a tangent-space **Normal map** for surface relief. Use **Metallic** and **Roughness** to set the finish. An optional linear texture multiplies metallic by its blue channel and roughness by its green channel.

All three pipelines draw the marking where the opaque receiver wrote matching depth. Skinned receivers follow their pose. If the projector overlaps a surface with custom vertex displacement, the engine uses a depth copy to reconstruct the visible surface and its normal. This path uses probes or sky for indirect light because the depth copy has no lightmap coordinates. Without readable depth, the engine keeps the mesh projection and displaced surfaces can have gaps.

## File layout

Choose **Vertex and fragment** when you need control over both stages. The following shader multiplies a texture by a tint and a brightness.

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

- Choose a unique name after `Shader` for materials and [Shader.Find](../API/Shader.md#find).
- For graphics use `#pragma surface` or the pair `#pragma vertex` and `#pragma fragment`. Add `#pragma mesh` to the pair for [generated passes](#custom-mesh-passes). A raw pair generates only color unless you name additional passes explicitly. To write a texture directly, use [`#pragma generate`](#render-texture-generators).
- Mesh inputs are `float3 POSITION`, `float3 NORMAL`, `float2 TEXCOORD0`, `float4 TANGENT`, `float4 COLOR0` and `float2 TEXCOORD1`. Declare the inputs you need.
- Use one `HLSLPROGRAM` block with HLSL 2021. Place shared functions in readable `.hlsl` or `.hlsli` files in the project Library. Include them by relative path, for example `#include "Shared/Wind.hlsli"`. The name `Lightsteam.hlsl` is reserved for the engine.
- The editor tracks included files and recompiles loaded shaders when they change. Game exports use the compiled programs.

Use **New > Shader Include** to create a shared `.hlsli` file.

The layout looks like a Unity shader, but `SubShader`, `Pass`, `Tags`, `LOD` and `CGPROGRAM` are errors. Put render states and `HLSLPROGRAM` directly inside `Shader`.

## Writing HLSL in the Code Editor

Press **Ctrl+Space** in a shader or include to see completions. Type `GetLight` to compare overloads, then press **Tab** or **Enter** to insert the name. After a declaration like `LightSample sun`, type `sun.` to see the fields and their types. Member suggestions recognize simple declarations of library structs. Hover over a library function or struct for its signature or fields, or search **API** below the source.

To try a different lighting model in **Surface**, select everything from `float3 lighting` through the `return` statement. Open **Snippets** above the source and choose `lsPBR`. Save and change `surface.roughness` to see how the highlight changes. You can also type `ls` on an empty line and choose a snippet from the completion popup.

| Snippet | Where to insert it |
|---|---|
| `lsLights`, `lsPBR`, `lsBands` | Replace the lighting and return lines after `clip` in the Surface template. Keep `base` and `context`. |
| `lsWind` | Insert above `Shade` in a surface without a deformation function. |
| `lsFog` | Insert before the final return in `frag` in the Fullscreen post effect template. |
| `lsChecker` | Replace the body of `Generate` in the Render texture generator template. |

Open **Passes** in a `.shader` tab to inspect the last successful compile. Expand a pass to see its material inputs. The panel lists the vertex attributes, entry points and project includes. A shadow pass that shares the depth program counts as one compiled variant with depth.

## Fullscreen post effects

Choose **New > Shader > Fullscreen post effect** and create a material with that shader. Then open [Post-Processing](../Editor/Post-Processing.md#your-own-effects), click **Add effect** and pick the material under **Your effects**. In C#, switch it through [PostProcessing](../API/PostProcessing.md#materialeffect). Start with **Brightness** at `1`. Change the tint and use its alpha to control how strongly the effect applies.

**Runs** in the Post-Processing window sets what the shader receives:

| Stage | `source` |
|---|---|
| **Before grading** | Linear scene color before exposure and tone mapping. Bright areas go above 1. Its size follows the render scale, or the pixel grid in Polyx. |
| **After grading** | The finished picture in linear color from 0 to 1, after the built-in effects and FXAA. It has the output size, or the size of the shared layer when a camera without effects draws on top. |

A color that you add yourself, such as fog, needs `LS_EncodeRadiance` before grading. The same call changes nothing after grading, so one shader can serve both stages.

The template draws a fullscreen triangle. Its vertex function maps `position.xy * 0.5 + 0.5` to UV coordinates with the origin at the lower left. Keep the `source` texture active in the fragment function. The camera binds the following inputs by name, so leave them out of `Properties`.

| Input | Sampler | Contents |
|---|---|---|
| `Texture2D source` | `sampler_source` | Scene color and alpha. Keep the source alpha when grading color. |
| `Texture2D<float> sceneDepth` | `sampler_sceneDepth` | Optional device depth from 0 to 1. Perspective depth is nonlinear. Without readable depth, the fallback is white. |

Raise **Show depth** to inspect depth. If the effect only needs color, remove the depth sample and its branch. Fullscreen shaders can use view data and material properties. Object transforms are unavailable.

The template calls `SampleSceneColor(source, sampler_source, input.uv)` and `SampleSceneDepth(sceneDepth, sampler_sceneDepth, input.uv)`. These helpers read the completed images you pass in. To add exponential fog, sample the depth at the same UV as the color, then call `ApplyFog(graded, fogColor, LinearEyeDepth(depth), density)`. A density of zero leaves the color unchanged. A normal texture must come from a separate capture supplied to the material.

## Render texture generators

Choose **New > Shader > Render texture generator**. Create a **Render Texture**, choose the shader under **Generator**, then use that texture as a material input. The supplied example draws animated rings. Adjust **Parameter** to shift them. Set **Generator** back to **Camera or UI** before using the texture as a camera or canvas output.

`#pragma generate Generate` calls `float4 Generate(float2 uv, float time, float parameter)` once per texel. The UV is the normalized center of that texel, measured from the lower left. Time is in seconds. Return linear RGBA between 0 and 1. Lightsteam writes the result to one RGBA8 image and handles partial 8 × 8 workgroups at the edges. This path requires compute and storage image support.

In C#, assign the shader to `renderTexture.Generator` and update `renderTexture.Parameter`. A changed parameter requests an update even in manual mode. Play overrides reset on Stop. Generators may use helper functions and shared includes. They cannot declare extra uniforms, textures, buffers, material properties or graphics stages.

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

Texture defaults are `"white"`, `"black"`, `"gray"` and `"bump"`. A texture named `albedo` uses a sampler named `sampler_albedo`. Each program can use up to 16 material textures. Use floating-point `Texture2D` reads for color and data textures.

## Material roles and rendering features

Use attributes in `Properties` to connect your own variable names to the importer, material controls, lighting and ray hits. For example, an opaque neon sign can expose the following inputs.

```hlsl
[BaseColor] paint ("Paint", Color) = (1, 1, 1, 1)
[Albedo] artwork ("Artwork", 2D) = "white"
[Emission] glowColor ("Neon", Color) = (0, 0.3, 1, 1)
[Metallic] metalAmount ("Metal", Range(0, 1)) = 0.8
[Roughness] width ("Roughness", Range(0, 1)) = 0.25
```

Declare and use these variables in the HLSL function. The attributes describe what each input means. Compatible standard names such as `albedo` and `roughness` are inferred automatically. An explicit attribute takes priority. Each role can be assigned once. Inspect [ShaderProperty.Semantic](../API/ShaderProperty.md#semantic) to find the role in scripts.

When changing shaders, material overrides follow compatible roles even if you rename the variables. For example, changing `paint` to `enamel` keeps the tint if both variables carry `[BaseColor]`.

Add `#pragma feature` inside `HLSLPROGRAM` for behavior that requires renderer participation. For example, `#pragma feature staticCoverage instanceColor` opts into both optimizations below. Remove an optimization when your shader no longer meets its conditions.

| Feature | When to use it |
| --- | --- |
| `decal` | A projected decal shader that reconstructs the receiver from scene depth |
| `refraction` | Sorted transparent draws that need the color of previously rendered layers |
| `subsurface` | Opaque diffusion driven by a positive `[Subsurface]` value |
| `instanceColor` | A surface that uses `GetInstanceColor` on its `[BaseColor]` tint |
| `vertexColor` | Your shader multiplies pigment and coverage by vertex RGBA. This tells ray hits, dynamic probes and the light baker to do the same. A `[VertexColor]` float property can switch the behavior per material. |
| `staticCoverage` | Surface coverage stays fixed for a given material and transform. Omit for time-based clipping or deformation. |
| `reflectionReplay` | A shader that reads the scene only in the opaque reflection replay |
| `materialRoughness` | A shader using the stock roughness and packed metallic-roughness map for reflection culling |

For a working example, inspect the corresponding package shader before implementing its special pass. [Shader.Features](../API/Shader.md#features) reports the declared features in a player too.

### Controlling secondary ray hits

For a moving surface, use `#pragma deform` or the [mesh template](#custom-mesh-passes). The Ray-tracing pipeline evaluates the moved vertices for opaque and cutout geometry on devices with vertex storage writes. For procedural color or emission, add a vertex function like the one below. See `Examples/SolarDissolve.shader` for animated coverage.

```hlsl
#pragma raySurface Hit
void Hit(SurfaceVertex vertex, inout RaySurface surface)
{
    surface.tint.rgb *= lerp(float3(0.2, 0.6, 1), 1.0, vertex.uv.y);
    surface.emission = float3(1, 0.2, 0) * saturate(vertex.uv.y);
}
```

The ray pass interpolates the results over each triangle. `tint` multiplies the material RGBA and `emission` adds linear radiance. Negative `metallic` and `roughness` keep the material maps. Use `SampleLevel` for texture reads. Fine pixel effects can lose detail on coarse meshes. For crisp cutouts use an albedo alpha map and a `[Cutoff]` threshold. Transparent objects and projected decals stay outside the ray geometry. CPU probes and static baking read material roles and vertex colors without running this GPU function.

## Built-in material shaders

Select one of these shaders directly on a material, or choose its template in **New > Shader** to save an editable copy with a new name.

| Shader | Use it for |
| --- | --- |
| `Lightsteam/Lit` | Lightweight diffuse and specular lighting with normal mapping. Adjust `color`, `albedo`, `specular`, `smoothness` and `emission`. |
| `Lightsteam/Unlit` | Show `color` and `albedo` without light response. Supports UV transforms, UV1, vertex tint and alpha cutoff. |
| `Lightsteam/Layered PBR` | Adds height mapping, coat, brushed anisotropy, cloth sheen, subsurface diffusion and thin-surface transmission. |
| `Lightsteam/Glass` | Refracts the completed layers behind each sorted glass draw with a selectable index of refraction and thickness-dependent absorption. |
| `Lightsteam/PBR` | The initial shader for new materials. Supports metallic, roughness, normal, occlusion, emission and [detail layers](Materials.md#detail-layers). |
| `Lightsteam/Cel` | Choose 2 to 12 bands or a custom ramp. Adjust band softness, shadow tint, normal map, rim and highlight shape. |
| `Lightsteam/Decal` | Project a lit texture onto opaque receivers in any pipeline. |
| `Lightsteam/Flat` | A constant normal per triangle. |
| `Lightsteam/VertexLit` | Computes direct diffuse lighting per vertex using the Forward+ light list, interpolates across triangles and adds indirect light per pixel. |
| `Lightsteam/MatCap` | Sample a material capture texture according to the view-space normal. |

Lit and PBR keep the same lighting across all three pipelines. PBR multiplies the blue channel of `metallicRoughness` by `metallic` and the green channel by `roughness`. It uses `occlusionMap` red for ambient occlusion, `normalMap` for tangent-space normals and `emissionMap` times `emission` for self-illumination. Use linear data for the first three maps. Each map can select UV1, scale its UVs, rotate them in radians and add an offset, in that order. `cutoff` rejects fragments with lower alpha.

## Global values

A variable that is not listed in `Properties` can take its value from C#, through [Shader.SetGlobalFloat](../API/Shader.md#setglobalfloat) and the other `SetGlobal` methods. A value set on a material wins over the global value. Global values reset when Play ends.

## Exporting script references

The [game build](../Building/Export.md) follows references from enabled scenes, prefabs and serialized script fields. For example, assigning a material to a script's material field includes the material, its shader programs and its texture dependencies. If a script uses only a name or UUID, add that asset under **Additional resources**. This applies to custom shaders found by name and textures loaded dynamically for `Shader.SetGlobalTexture`. Shared HLSL includes compile into the shader and need no separate entry.

## Render states

| State | Values | Default |
| --- | --- | --- |
| `Blend` | `Off`, `SrcAlpha OneMinusSrcAlpha`, `One OneMinusSrcAlpha`, `One One`, `SrcAlpha One`, `DstColor Zero` | `Off` |
| `Cull` | `Back`, `Front`, `Off` | `Back` |
| `ZWrite` | `On`, `Off` | `On` |

A [material](Materials.md#render-state) can override each state. Blended objects draw after opaque ones, farthest first.

For ordinary alpha transparency, write `Blend SrcAlpha OneMinusSrcAlpha` in the shader. The shorter name **Alpha** belongs to the material settings.

## Lightsteam.hlsl

### Lighting a pixel

Use `GetLight(i, context)`, `GetIndirectDiffuse(context)` and
`SampleReflection(context, roughness)` to receive the scene's active visibility
and indirect light sources. The same calls support [hardware ray tracing](../Editor/Lighting.md#hardware-ray-tracing).
Your shader still chooses the response, including cel bands. An unlit shader
or a shader that supplies all its own lighting can ignore these functions.

For custom reflections, set the world normal on the surface function's
`inout LightingContext` and call `SetRayRoughness` before sampling. The
generated capture pass uses the same normal and roughness to trace the ray.
For example, the following lines belong in the surface function.

```hlsl
float width = saturate(roughness);
SetRayRoughness(width);
float3 reflected = SampleReflection(context, width);
```

`SampleReflection`, `ShadePBR` and `ShadeLayeredPBR` request reflections automatically.
When several layers reflect, capture uses the smoothest one. An explicit
`SetRayRoughness` overrides that choice. A surface with no reflection request
skips glossy rays, as do roughness values of 0.7 and above. For an explicit capture pass, return
`CaptureMask(context.normalWS, coverage)` after setting roughness.
A depth-only shader uses geometric normals at its own pixels. Other surfaces keep their captured normals and roughness. For reflected objects, see [secondary ray hits](#controlling-secondary-ray-hits).

Generated surface and mesh passes encode HDR output automatically. In raw lit
fragment programs, call `LS_EncodeRadiance(rgb)` once on scene-linear RGB
before writing camera color. Leave alpha, multiplicative factors, depth and
non-color data unchanged. A fullscreen input is already scaled. Use
`LS_PreExposure()` when matching a scene-linear threshold to that input.

Surface and mesh shaders get the extended library automatically. For a raw fragment program, add `#pragma lighting` alongside your vertex and fragment pragmas and include `Lightsteam.hlsl`. Build the context once with `GetLightingContext(positionWS, normalWS, input.position.xy)`. The last argument is the raster pixel from `SV_Position`.

| Function | Result |
| --- | --- |
| `ShadeLambert(context)` | Lambert diffuse lighting for the vertex and fragment template. Direct light includes the cosine and 1/π factors. Indirect lighting includes its own normalization. Multiply by albedo once. |
| `ShadeDiffuse(context)` | Diffuse lighting with unit direct-light scale. Multiply by albedo once. |
| `ShadePBR(context, surface)` | Final linear RGB. Fill `PBRSurface` with `albedo`, `metallic`, `roughness`, `occlusion` and `emission`. |
| `ShadeLayeredPBR(context, surface, layers)` | Start with `PBRLayers layers = DefaultPBRLayers(input.tangentWS)`. Set `coat`, `anisotropy`, `sheen`, `subsurface` or `transmission` individually. |
| `ShadeGlass(context, surface, layers, input.position.z, coverage)` | Returns RGBA for an alpha-blended shader with depth writes off. Define `LS_CUSTOM_FOG` to avoid applying height fog twice. Requires the opaque snapshot for refraction. |
| `ParallaxUV(heightMap, heightSampler, uv, scale, context, input.tangentWS)` | Offset UVs using red-channel heights. Use the same coordinates for coverage in auxiliary passes. |
| `HeightNormal(heightMap, heightSampler, uv, strength)` | Estimate a tangent-space normal from neighboring heights. |
| `VolumeTransmittance(attenuationColor, attenuationDistance, pathLength)` | RGB fraction transmitted along a path. Use consistent distance units. |
| `SubsurfaceDiffuse(nl, scatterColor, thickness)` | Local diffuse scattering with backlighting through thin regions. |
| `ShadeBands(context, baseColor, bands, rim, highlights)` | Banded diffuse, rim lighting and highlights. |
| `TryGetMainLight(context, light)` | Writes the main directional light to a `LightSample`. Returns false and clears the sample when absent. |
| `GetLightCount(context)` | Number of candidate lights for this pixel. May be zero. |
| `GetLight(i, context)` | A `LightSample`. Use indices from zero up to the count, exclusive. |
| `GetIndirectDiffuse(context)` | Diffuse light including ambient occlusion. Uses a valid [lightmap or interpolated probe](BakedLighting.md), then falls back to the camera panorama or scene ambient. |
| `GetUnoccludedIndirectDiffuse(context)` | The same light before screen-space ambient occlusion. |
| `HasBakedDiffuse(context)` | True when a valid lightmap or probe supplies the indirect light. |
| `GetLightmapUV(uv, uv1, vertexID)` | In an explicit vertex shader, pass both UV channels and the `uint` from `SV_VertexID`. Interpolate the returned `float2` and assign it to `context.lightmapUV` in the fragment. Surface shaders do this automatically. |
| `SampleReflection(context, roughness)` | Box-projected [local reflections](../API/Skybox.md#local-reflections) blended with the global panorama. Roughness from zero to one selects progressively wider filters. Returns black where no reflection is available. |

`light.direction` points toward the source. `light.color` includes tint, intensity, distance falloff, cone falloff and shadow visibility. Multiply it by your normal response. When handling the main light separately, skip its `id` in the loop to avoid lighting the pixel twice.

For custom falloff, compute the direct term from `sourceColor * distanceAttenuation * coneAttenuation * shadowVisibility`. The source color includes intensity. Shadow visibility is one for an unshadowed pixel. `type` is 0 for directional, 1 for point, 2 for spot and 3 for rectangular area lights. Local lights also have `distance` and `range`. The same calls work with clustered lighting and the fallback light list.

### Imported layers

glTF material import reads clear coat, sheen, anisotropy, transmission,
volume and IOR extensions. Check the texture transforms and the resulting
layer parameters on import. Skin diffusion samples nearby screen pixels,
so the effect depends on visible geometry. Glass takes a copy between
sorted panes and cannot recover offscreen or hidden geometry.

### Layered surface example

In a surface shader, keep your existing UVs, normal and coverage and choose a layer response in `Shade`.
For a brushed, clear-coated material, fill `PBRSurface surface` first and then use the following lines.

```hlsl
PBRLayers layers = DefaultPBRLayers(input.tangentWS);
layers.coat = 0.8;
layers.coatRoughness = 0.12;
layers.anisotropy = 0.65;
layers.anisotropyRotation = 0.35; // radians
return float4(ShadeLayeredPBR(context, surface, layers), coverage);
```

The ordinary PBR and layered paths compensate for lost energy at high roughness. The
screen-reflection option uses the roughness and normal passed to the shared reflection
functions. Opaque shaders that call those functions are eligible for a depth-equal replay.
A screen miss uses local probes or the sky. Glass samples opaque color and depth before
sorted transparency, so other transparent layers are absent from its refracted image.

### Surface helpers

| Function | Result |
| --- | --- |
| `GetViewDirectionWS(positionWS)` | World direction toward the viewer, constant under orthographic projection. |
| `GetSurfaceStyle()` | Returns the view pipeline ID. Rasterized is 0, Ray-tracing is 1 and Polyx is 2. Materials choose their own shading in every pipeline. |
| `SelectionMask(depth)` | A `float4` for editor picking and outlines. Pass the fragment's `SV_Position.z` after applying coverage. |
| `GetScreenUV(pixelPosition)`, `GetLogicalPixel(pixelPosition)` | Normalized coordinates or integer pixels relative to the active raster viewport. |
| `LinearEyeDepth(depth)`, `ReconstructWorldPosition(uv, depth)` | Eye distance along the camera axis or world position from raster depth. |
| `SampleSceneColor(image, imageSampler, uv)` | Read a `float4` from a `Texture2D<float4>` at mip zero. |
| `SampleSceneDepth(image, imageSampler, uv)` | Read raw device depth from a `Texture2D<float>` at mip zero. Use `LinearEyeDepth` before applying distance fog. |
| `SampleSceneNormal(image, imageSampler, uv)` | Decode a linear `Texture2D<float4>` containing world normals mapped to RGB from 0 to 1. Returns a normalized `float3`. |
| `ApplyFog(color, fogColor, eyeDepth, density)` | Mix two linear `float3` colors with exponential falloff. Density is measured per world unit. |
| `TransformUV(uv, scaleOffset, rotation)` | Scale by XY, rotate in radians and add ZW. Rotation defaults to zero. |
| `UnpackNormal(sampleValue, scale)`, `TangentToWorld(normalTS, normalWS, tangentWS)` | Decode a normal map and transform the result to world space. Scale defaults to one. |
| `BlendDetailNormal(base, detail)` | Reorient a detail normal around the base normal. Both inputs are decoded tangent-space normals. |
| `FilterRoughness(roughness, normalWS)` | Reduce shimmering highlights based on how the world normal varies across a pixel. Use in a fragment or surface function. |
| `FlatNormal(positionWS, reference)` | Face normal oriented toward a reference normal. Use in a fragment function. |
| `RimFactor(context, power)` | Higher values near the silhouette. |
| `SampleLightRamp(amount, bands)`, `SampleLightRamp(ramp, sampler_ramp, amount)` | Quantize a scalar or read a horizontal color ramp. Values 0 and 1 address the centers of the first and last texels. |
| `OrderedDither(pixel)`, `SamplePalette(palette, sampler_palette, index, size)` | A repeating 4×4 threshold or a color from a horizontal palette. |

### Shared transforms and lighting

Build a lighting context once per fragment. The helpers use the same light list and shadow visibility as the material shaders.

| Function | Returns |
| --- | --- |
| `ObjectToClipPos(position)` | Screen position of a vertex. Use it for `SV_POSITION`. |
| `ObjectToWorldPos(position)`, `WorldToClipPos(position)` | The two halves of the step above. |
| `ObjectToWorldDir(direction)`, `ObjectToWorldNormal(normal)` | World directions. |
| `WorldSpaceViewDir(position)` | Direction from a world position to the camera. |
| `ShadeLambert(context)` | Diffuse lighting including indirect light. |
| `ShadeSpecular(context, smoothness)` | Direct highlights with shadow visibility. |
| `GetAmbientLight()` | Scene ambient light. |
| `GetLightCount(context)`, `GetLight(index, context)` | Iterate [lights affecting this pixel](#lighting-a-pixel). |

| Value | Contents |
| --- | --- |
| `_Time` | Seconds as (t / 20, t, t * 2, t * 3) |
| `_WorldSpaceCameraPos` | World position of the camera |
| `_ScreenParams` | Width and height of the view in pixels, then 1 + 1/width and 1 + 1/height |

During Play, `_Time` follows [WorldTime.Elapsed](../API/WorldTime.md#elapsed) and freezes during world or editor pause.

## Color

Lighting uses linear color. Color properties and color textures are converted from sRGB. For normal maps and masks, right-click the texture in the Library and turn on **Linear data (normal maps, masks)**.

## Errors

Open **Problems** below the source and click an error with a location to jump to the line in the shader or a nested include. Open a shared include to see errors from shaders that failed while using it. Expand **Compiler output** for the original message. Underlines refer to saved code and clear as you edit.

The [Console](../Editor/Console.md) also shows compile errors with its **Engine** button enabled. The last working version stays in use until you fix the error. An object whose shader is missing, or has never compiled, is magenta.

[Materials](Materials.md) · [Shader API](../API/Shader.md) · [Building games](../Building/Export.md)
