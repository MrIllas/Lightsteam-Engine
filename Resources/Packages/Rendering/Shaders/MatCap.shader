Shader "Lightsteam/MatCap"
{
	Properties
	{
		[BaseColor] color ("Color", Color) = (1, 1, 1, 1)
		[Albedo] albedo ("Albedo", 2D) = "white"
		[Cutoff] cutoff ("Alpha cutoff", Range(0, 1)) = 0
		[Emission] emission ("Emission", Color) = (0, 0, 0, 1)
		matcap ("Material capture", 2D) = "white"
		[NormalMap] normalMap ("Normal map", 2D) = "bump"
		normalScale ("Normal strength", Float) = 1
		strength ("Capture strength", Range(0, 1)) = 1
	}
	HLSLPROGRAM
	#pragma surface Shade
	#pragma feature staticCoverage instanceColor vertexColor
	#include "Lightsteam.hlsl"
	float4 color, emission;
	float cutoff, normalScale, strength;
	Texture2D albedo, matcap, normalMap;
	SamplerState sampler_albedo, sampler_matcap, sampler_normalMap;
	float4 Shade(SurfaceInput input, inout LightingContext context)
	{
		float4 base = GetInstanceColor(color) * input.color * albedo.Sample(sampler_albedo, input.uv);
		clip(base.a - cutoff);
		context.normalWS = SampleNormalWS(normalMap, sampler_normalMap, input.uv, normalScale, input, context);
		float3 capture = matcap.Sample(sampler_matcap, MatCapUV(context)).rgb;
		return float4(base.rgb * lerp(1.0.xxx, capture, strength) + emission.rgb, base.a);
	}
	ENDHLSL
}
