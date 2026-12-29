Shader "Custom/WindGarden"
{
	Properties
	{
		[BaseColor] leafTint ("Leaf tint", Color) = (0.32, 0.87, 0.57, 1)
		breeze ("Breeze", Range(0, 0.24)) = 0.15
	}

	Cull Off
	HLSLPROGRAM
	#pragma surface Shade
	#pragma deform Wind
	#pragma bounds 0.24
	#pragma raySurface LeafHit
	#include "Lightsteam.hlsl"

	float4 leafTint;
	float breeze;

	void Wind(inout SurfaceVertex vertex, float time)
	{
		float tip = 1 - vertex.uv.y;
		float phase = time * 1.8 + vertex.position.z * 2 + vertex.position.y;
		vertex.position.x += clamp(breeze, 0, 0.24) * tip * tip * sin(phase);
	}

	float3 Pigment(float2 uv)
	{
		float midrib = 1 - smoothstep(0, 0.04, abs(uv.x - 0.5));
		float3 jade = lerp(float3(1, 1, 0.46), float3(0.1, 0.25, 0.34), uv.y);
		return lerp(jade, float3(2.4, 1.1, 0.5), midrib);
	}

	void LeafHit(SurfaceVertex vertex, inout RaySurface surface)
	{
		surface.tint.rgb *= Pigment(vertex.uv);
	}

	float4 Shade(SurfaceInput input, LightingContext context)
	{
		float3 leaf = leafTint.rgb * Pigment(input.uv);
		float3 light = GetIndirectDiffuse(context);
		for (int i = 0; i < GetLightCount(context); ++i)
		{
			LightSample lamp = GetLight(i, context);
			float facing = dot(context.normalWS, lamp.direction);
			light += lamp.color * (saturate(facing) + 0.4 * saturate(-facing));
		}
		return float4(leaf * light + 0.09 * ShadeSpecular(context, 0.32), 1);
	}
	ENDHLSL
}
