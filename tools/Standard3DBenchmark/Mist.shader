Shader "Temple/River mist"
{
	Properties
	{
		albedo ("Smoke atlas", 2D) = "white"
	}
	Blend SrcAlpha OneMinusSrcAlpha
	Cull Off
	ZWrite Off
	HLSLPROGRAM
	#pragma surface Shade
	#include "Lightsteam.hlsl"
	Texture2D albedo;
	SamplerState sampler_albedo;

	float4 Shade(SurfaceInput input, LightingContext context)
	{
		float2 uv = (2 + clamp(input.uv, .02, .98)) / 5;
		float smoke = albedo.Sample(sampler_albedo, uv).r;
		float fade = SoftIntersection(input.position, .35);
		return float4(.54, .71, .8, saturate(smoke * 4) * fade);
	}
	ENDHLSL
}
