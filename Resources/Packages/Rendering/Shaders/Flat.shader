Shader "Lightsteam/Flat"
{
	Properties
	{
		[BaseColor] color ("Color", Color) = (1, 1, 1, 1)
		[Albedo] albedo ("Albedo", 2D) = "white"
		[Cutoff] cutoff ("Alpha cutoff", Range(0, 1)) = 0
		[Emission] emission ("Emission", Color) = (0, 0, 0, 1)
	}
	HLSLPROGRAM
	#pragma surface Shade
	#pragma feature staticCoverage instanceColor vertexColor
	#include "Lightsteam.hlsl"
	float4 color, emission;
	float cutoff;
	Texture2D albedo;
	SamplerState sampler_albedo;
	float4 Shade(SurfaceInput input, inout LightingContext context)
	{
		float4 base = GetInstanceColor(color) * input.color * albedo.Sample(sampler_albedo, input.uv);
		clip(base.a - cutoff);
		context.normalWS = FlatNormal(input.positionWS, context.normalWS);
		return float4(base.rgb * ShadeDiffuse(context) + emission.rgb, base.a);
	}
	ENDHLSL
}
