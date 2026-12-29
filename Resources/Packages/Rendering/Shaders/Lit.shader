Shader "Lightsteam/Lit"
{
	Properties
	{
		[BaseColor] color ("Color", Color) = (1, 1, 1, 1)
		[Albedo] albedo ("Albedo", 2D) = "white"
		[NormalMap] normalMap ("Normal map", 2D) = "bump"
		normalScale ("Normal strength", Float) = 1
		specular ("Specular", Range(0, 1)) = 0.5
		smoothness ("Smoothness", Range(0, 1)) = 0.5
		[Emission] emission ("Emission", Color) = (0, 0, 0, 1)
		[Cutoff] cutoff ("Alpha cutoff", Range(0, 1)) = 0
	}

	HLSLPROGRAM
	#pragma surface Shade
	#pragma feature staticCoverage instanceColor vertexColor
	#include "Lightsteam.hlsl"

	float4 color, emission;
	float normalScale, specular, smoothness, cutoff;
	Texture2D albedo, normalMap;
	SamplerState sampler_albedo, sampler_normalMap;

	float4 Shade(SurfaceInput input, inout LightingContext context)
	{
		float4 base = albedo.Sample(sampler_albedo, input.uv) * GetInstanceColor(color) * input.color;
		clip(base.a - cutoff);
		context.normalWS = SampleNormalWS(normalMap, sampler_normalMap, input.uv, normalScale, input, context);
		return float4(ShadeLit(context, base.rgb, smoothness, specular) + emission.rgb, base.a);
	}
	ENDHLSL
}
