Shader "Lightsteam/Unlit"
{
	Properties
	{
		[BaseColor] color ("Color", Color) = (1, 1, 1, 1)
		[Albedo] albedo ("Albedo", 2D) = "white"
		[Cutoff] cutoff ("Alpha cutoff", Range(0, 1)) = 0
		[Emission] emission ("Emission", Color) = (0, 0, 0, 1)
		[EmissionMap] emissionMap ("Emission map", 2D) = "white"
		uvTransform ("Albedo UV scale and offset", Vector) = (1, 1, 0, 0)
		uvRotation ("Albedo rotation in radians", Float) = 0
		[Toggle] albedoUV ("Albedo uses UV1", Float) = 0
		[Toggle] vertexColor ("Multiply vertex color", Float) = 0
	}

	HLSLPROGRAM
	#pragma surface Shade
	#pragma feature staticCoverage instanceColor
	#include "Lightsteam.hlsl"

	float4 color, uvTransform, emission;
	float cutoff, uvRotation, albedoUV, vertexColor;
	Texture2D albedo, emissionMap;
	SamplerState sampler_albedo, sampler_emissionMap;

	float4 Shade(SurfaceInput input, LightingContext context)
	{
		float2 uv = TransformUV(albedoUV > 0.5 ? input.uv1 : input.uv, uvTransform, uvRotation);
		float4 base = albedo.Sample(sampler_albedo, uv) * GetInstanceColor(color);
		if (vertexColor > 0.5) base *= input.color;
		clip(base.a - cutoff);
		[branch] if (any(emission.rgb > 0))
		{
			base.rgb += emission.rgb * emissionMap.Sample(sampler_emissionMap, input.uv).rgb;
		}
		return base;
	}
	ENDHLSL
}
