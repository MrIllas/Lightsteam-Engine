Shader "Custom/NewShader"
{
	Properties
	{
		[BaseColor] tint ("Tint", Color) = (1, 1, 1, 1)
		[Albedo] albedo ("Albedo", 2D) = "white"
		[Cutoff] cutoff ("Alpha cutoff", Range(0, 1)) = 0
	}

	HLSLPROGRAM
	#pragma vertex vert
	#pragma fragment frag
	#pragma mesh
	#pragma feature instanceColor
	#include "Lightsteam.hlsl"

	float4 tint;
	float cutoff;
	Texture2D albedo;
	SamplerState sampler_albedo;

	struct Varyings
	{
		float4 position : SV_POSITION;
		float2 uv : TEXCOORD0;
		float3 normal : TEXCOORD1;
		float3 world : TEXCOORD2;
		float2 lightmapUV : TEXCOORD3;
	};

	// Animate with time so the motion pass can replay the previous frame.
	// Add #pragma bounds with the maximum displacement for frustum culling.
	Varyings vert(SurfaceVertex input, uint vertexID, float time)
	{
		Varyings output;
		output.world = ObjectToWorldPos(input.position);
		output.position = WorldToClipPos(output.world);
		output.normal = ObjectToWorldNormal(input.normal);
		output.uv = input.uv;
		output.lightmapUV = GetLightmapUV(input.uv, input.uv1, vertexID);
		return output;
	}

	float4 frag(Varyings input) : SV_Target
	{
		float4 surface = albedo.Sample(sampler_albedo, input.uv) * GetInstanceColor(tint);
		clip(surface.a - cutoff);
		LightingContext context = GetLightingContext(input.world, input.normal, input.position.xy);
		context.lightmapUV = input.lightmapUV;
		surface.rgb *= ShadeLambert(context);
		return surface;
	}
	ENDHLSL
}
