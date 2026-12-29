Shader "Custom/NewShader"
{
	Properties
	{
		tint ("Tint and strength", Color) = (1, 1, 1, 1)
		brightness ("Brightness", Range(0, 4)) = 1
		depthMix ("Show depth", Range(0, 1)) = 0
	}

	Cull Off
	ZWrite Off
	HLSLPROGRAM
	#pragma vertex vert
	#pragma fragment frag
	#pragma lighting
	#include "Lightsteam.hlsl"

	float4 tint;
	float brightness, depthMix;
	Texture2D source;
	SamplerState sampler_source;
	Texture2D<float> sceneDepth;
	SamplerState sampler_sceneDepth;

	struct Varyings
	{
		float4 position : SV_Position;
		float2 uv : TEXCOORD0;
	};

	Varyings vert(float3 position : POSITION)
	{
		Varyings output;
		output.position = float4(position.xy, 0, 1);
		output.uv = position.xy * 0.5 + 0.5;
		return output;
	}

	float4 frag(Varyings input) : SV_Target
	{
		float4 pixel = SampleSceneColor(source, sampler_source, input.uv);
		float3 graded = pixel.rgb * tint.rgb * brightness;
		if (depthMix > 0)
		{
			float depth = SampleSceneDepth(sceneDepth, sampler_sceneDepth, input.uv);
			graded = lerp(graded, depth.xxx * (pixel.a * LS_PreExposure()), saturate(depthMix));
		}
		return float4(lerp(pixel.rgb, graded, saturate(tint.a)), pixel.a);
	}
	ENDHLSL
}
