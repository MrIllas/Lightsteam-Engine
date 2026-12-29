#ifndef LIGHTSTEAM_SURFACE_INCLUDED
#define LIGHTSTEAM_SURFACE_INCLUDED

#include "ShaderLibrary/Reflections.hlsl"
#include "ShaderLibrary/Textures.hlsl"

struct SurfaceVertex
{
	float3 position : POSITION;
	float3 normal : NORMAL;
	float2 uv : TEXCOORD0;
	float4 tangent : TANGENT;
	float4 color : COLOR0;
	float2 uv1 : TEXCOORD1;
};

// Secondary material evaluated at displaced vertices, before interpolation.
// A negative metallic or roughness inherits the corresponding material map.
struct RaySurface
{
	float4 tint;
	float3 emission;
	float metallic;
	float roughness;
};

struct SurfaceInput
{
	float4 position : SV_Position;
	float3 positionWS : TEXCOORD0;
	float3 normalWS : TEXCOORD1;
	float2 uv : TEXCOORD2;
	float2 uv1 : TEXCOORD3;
	float4 color : TEXCOORD4;
	float4 tangentWS : TEXCOORD5;
	float4 currentClip : TEXCOORD6;
	float4 previousClip : TEXCOORD7;
	float3 vertexLight : TEXCOORD8;
	float2 lightmapUV : TEXCOORD10;
#if LS_PASS == 5
	nointerpolation uint instanceID : TEXCOORD9;
#endif
};

struct PBRSurface
{
	float3 albedo;
	float metallic;
	float roughness;
	float occlusion;
	float3 emission;
};

float3 LS_DebugSurface(LightingContext context, float depth)
{
	int mode = int(LS_Occlusion.w);
	if (mode == 1) return (1 - exp(-.1 * LinearEyeDepth(depth))).xxx;
	if (mode == 2) return context.normalWS * .5 + .5;
	if (mode == 3)
	{
		float count = GetLightCount(context);
		float tile = any((GetLogicalPixel(context.pixelPosition) & 15) == 0) ? .35 : 1;
		return saturate(float3(count / 16, count / 4, .1)) * tile;
	}
	if (mode == 4)
	{
		if (LS_Shadow.x < 1) return 0;
		float2 uv = GetScreenUV(context.pixelPosition);
		float z = LS_ShadowAtlas.SampleLevel(LS_ShadowSampler, uv, 0);
		return (1 - z).xxx;
	}
	if (mode == 5) return GetAmbientOcclusion(context).xxx;
	return GetUnoccludedIndirectDiffuse(context);
}

// Height is white at the top. Interpolate the first crossing of a bounded ray
// and the sampled relief. Gradients must be taken before the divergent search.
float2 ParallaxUV(Texture2D heightMap, SamplerState heightSampler, float2 uv, float scale, LightingContext context, float4 tangentWS)
{
	float2 dx = ddx(uv);
	float2 dy = ddy(uv);
	float nv = saturate(dot(context.normalWS, context.viewWS));
	float3 t = LS_SurfaceTangent(context.normalWS, tangentWS.xyz);
	float3 b = cross(context.normalWS, t) * (tangentWS.w < 0 ? -1 : 1);
	float2 ray = float2(dot(context.viewWS, t), dot(context.viewWS, b));
	ray *= max(scale, 0) * smoothstep(0, 0.15, nv) / max(nv, 0.15);
	float steps = round(lerp(24, 8, nv));
	float previous = 1 - saturate(heightMap.SampleGrad(heightSampler, uv, dx, dy).r);
	[loop] for (int i = 1; i <= int(steps) && previous > 0; ++i)
	{
		float depth = i / steps;
		float height = heightMap.SampleGrad(heightSampler, uv - depth * ray, dx, dy).r;
		float remaining = 1 - saturate(height) - depth;
		if (remaining <= 0)
		{
			float fraction = previous / max(previous - remaining, 1e-6);
			return uv - ray * ((i - 1 + fraction) / steps);
		}
		previous = remaining;
	}
	return uv;
}

// Central differences span at least a pixel footprint to keep relief stable
// at a distance. Strength is the peak-to-valley height in UV units.
float3 HeightNormal(Texture2D heightMap, SamplerState heightSampler, float2 uv, float strength)
{
	uint width, height;
	heightMap.GetDimensions(width, height);
	float2 dx = ddx(uv);
	float2 dy = ddy(uv);
	float2 span = max(1.0 / float2(width, height), abs(dx) + abs(dy));
	float2 u = float2(span.x, 0);
	float2 v = float2(0, span.y);
	float du = heightMap.SampleGrad(heightSampler, uv - u, dx, dy).r - heightMap.SampleGrad(heightSampler, uv + u, dx, dy).r;
	float dv = heightMap.SampleGrad(heightSampler, uv - v, dx, dy).r - heightMap.SampleGrad(heightSampler, uv + v, dx, dy).r;
	return LS_Unit(float3(float2(du, dv) * (0.5 * strength / span), 1));
}

float RimFactor(LightingContext context, float power)
{
	return pow(saturate(1 - dot(context.normalWS, context.viewWS)), max(0.001, power));
}

PBRSurface DefaultPBRSurface(float3 albedo)
{
	PBRSurface surface;
	surface.albedo = albedo;
	surface.metallic = 0;
	surface.roughness = 0.5;
	surface.occlusion = 1;
	surface.emission = 0;
	return surface;
}

float3 SampleNormalWS(Texture2D normalMap, SamplerState normalSampler, float2 uv,
	float strength, SurfaceInput input, LightingContext context)
{
	return SampleNormalWS(normalMap, normalSampler, uv, strength, context.normalWS, input.tangentWS);
}

#endif
