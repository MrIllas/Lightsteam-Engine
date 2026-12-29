Shader "Lightsteam/Cel"
{
	Properties
	{
		[BaseColor] color ("Color", Color) = (1, 1, 1, 1)
		[Albedo] albedo ("Albedo", 2D) = "white"
		[NormalMap] normalMap ("Normal map", 2D) = "bump"
		normalScale ("Normal strength", Float) = 1
		bands ("Bands", Range(2, 12)) = 4
		bandSoftness ("Band softness", Range(0, 0.5)) = 0.035
		shadowColor ("Shadow tint", Color) = (0, 0, 0, 1)
		[Toggle] useRamp ("Use custom ramp", Float) = 0
		ramp ("Light ramp", 2D) = "white"
		rim ("Rim", Range(0, 1)) = 0.15
		rimPower ("Rim power", Range(0.1, 12)) = 3
		rimColor ("Rim color", Color) = (1, 1, 1, 1)
		highlight ("Highlight", Range(0, 1)) = 0.25
		highlightSize ("Highlight size", Range(0.001, 0.5)) = 0.03
		highlightColor ("Highlight color", Color) = (1, 1, 1, 1)
		[Cutoff] cutoff ("Alpha cutoff", Range(0, 1)) = 0
	}

	HLSLPROGRAM
	#pragma surface Shade
	#pragma feature staticCoverage instanceColor vertexColor
	#include "Lightsteam.hlsl"

	float4 color, shadowColor, rimColor, highlightColor;
	float normalScale, bands, bandSoftness, rim, rimPower, highlight, highlightSize, cutoff, useRamp;
	Texture2D albedo, normalMap, ramp;
	SamplerState sampler_albedo, sampler_normalMap, sampler_ramp;

	float4 Shade(SurfaceInput input, inout LightingContext context)
	{
		float4 base = albedo.Sample(sampler_albedo, input.uv) * GetInstanceColor(color) * input.color;
		clip(base.a - cutoff);
		context.normalWS = SampleNormalWS(normalMap, sampler_normalMap, input.uv, normalScale, input, context);
		CelSettings settings;
		settings.bands = bands;
		settings.bandSoftness = bandSoftness;
		settings.shadowColor = shadowColor.rgb;
		settings.rim = rim;
		settings.rimPower = rimPower;
		settings.rimColor = rimColor.rgb;
		settings.highlight = highlight;
		settings.highlightSize = highlightSize;
		settings.highlightColor = highlightColor.rgb;
		return float4(ShadeCel(context, base.rgb, settings, ramp, sampler_ramp, useRamp > 0.5), base.a);
	}
	ENDHLSL
}
