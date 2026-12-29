Shader "Custom/NewShader"
{
	Properties
	{
		[BaseColor] tint ("Tint", Color) = (1, 1, 1, 1)
		[Albedo] albedo ("Albedo", 2D) = "white"
		[Cutoff] cutoff ("Alpha cutoff", Range(0, 1)) = 0
	}

	HLSLPROGRAM
	#pragma surface Shade
	#pragma feature instanceColor
	#include "Lightsteam.hlsl"

	float4 tint;
	float cutoff;
	Texture2D albedo;
	SamplerState sampler_albedo;

	float4 Shade(SurfaceInput input, LightingContext context)
	{
		float4 base = albedo.Sample(sampler_albedo, input.uv) * GetInstanceColor(tint);
		clip(base.a - cutoff);
		float3 lighting = ShadeLambert(context);
		return float4(base.rgb * lighting, base.a);
	}
	ENDHLSL
}
