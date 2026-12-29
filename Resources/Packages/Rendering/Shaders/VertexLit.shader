Shader "Lightsteam/VertexLit"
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
	#define LS_VERTEX_LIGHTING
	#include "Lightsteam.hlsl"
	float4 color, emission;
	float cutoff;
	Texture2D albedo;
	SamplerState sampler_albedo;
	float4 Shade(SurfaceInput input, LightingContext context)
	{
		float4 base = GetInstanceColor(color) * input.color * albedo.Sample(sampler_albedo, input.uv);
		clip(base.a - cutoff);
		float3 lighting = input.vertexLight + GetIndirectDiffuse(context);
		return float4(base.rgb * lighting + emission.rgb, base.a);
	}
	ENDHLSL
}
