Shader "Temple/Wind in the canopy"
{
	Properties
	{
		albedo ("Leaf atlas", 2D) = "white"
		cutoff ("Coverage", Range(0, 1)) = 0.44
	}
	Cull Off
	HLSLPROGRAM
	#pragma surface Shade
	#pragma deform Wind
	#pragma bounds 0.002
	#include "Lightsteam.hlsl"
	Texture2D albedo;
	SamplerState sampler_albedo;
	float cutoff;

	void Wind(inout SurfaceVertex vertex, float time)
	{
		float3 p = ObjectToWorldPos(vertex.position);
		float phase = .8 * p.x + 1.7 * p.z + time * 2.2;
		vertex.position.x += .0015 * smoothstep(.3, 5, p.y) * sin(phase);
	}

	float4 Shade(SurfaceInput input, LightingContext context)
	{
		float4 leaves = albedo.Sample(sampler_albedo, input.uv);
		clip(leaves.a - cutoff);
		float3 sun = ShadeBands(context, leaves.rgb, 3, 0, .07);
		return float4(sun + leaves.rgb * float3(.1, .14, .04), 1);
	}
	ENDHLSL
}
