Shader "Custom/NewShader"
{
	Properties
	{
		color ("Water tint and opacity", Color) = (0.04, 0.42, 0.51, 0.62)
		reflectionTint ("Reflection tint", Color) = (0.68, 0.90, 1, 1)
		waveHeight ("Wave height", Range(0, 1)) = 0.1
		wavelength ("Wavelength", Range(0.1, 20)) = 3
		waveSpeed ("Wave speed", Float) = 0.7
		roughness ("Ripple roughness", Range(0, 1)) = 0.22
		distortion ("Refraction", Range(0, 0.1)) = 0.015
		shoreFade ("Shore fade", Range(0, 2)) = 0.12
	}

	Blend SrcAlpha OneMinusSrcAlpha
	Cull Off
	ZWrite Off
	HLSLPROGRAM
	#pragma surface Shade
	#pragma deform Waves
	#define LS_CUSTOM_FOG
	#pragma bounds 1.35
	#include "Lightsteam.hlsl"

	float4 color, reflectionTint;
	float waveHeight, wavelength, waveSpeed, roughness, distortion, shoreFade;

	// Use a subdivided XZ plane. Differentiate the two waves for a matching normal.
	void Waves(inout SurfaceVertex vertex, float time)
	{
		float2 along = float2(0.8, 0.6);
		float2 across = float2(-0.6, 0.8);
		float k = 6.2831853 / max(wavelength, 0.001);
		float phase = k * (dot(vertex.position.xz, along) - time * waveSpeed);
		float ripple = k * (1.9 * dot(vertex.position.xz, across) - time * waveSpeed * 1.35);
		vertex.position.y += waveHeight * (sin(phase) + 0.35 * sin(ripple));
		float2 slope = k * waveHeight * (cos(phase) * along + 0.35 * 1.9 * cos(ripple) * across);
		vertex.normal = normalize(float3(-slope.x, 1, -slope.y));
		vertex.tangent = float4(normalize(float3(1, slope.x, 0)), -1);
	}

	float4 Shade(SurfaceInput input, LightingContext context)
	{
		float fresnel = 0.02 + 0.98 * RimFactor(context, 5);
		float3 diffuse = GetIndirectDiffuse(context);
		float3 glints = 0;
		float power = lerp(256, 8, saturate(roughness));
		float3 reflected = reflect(-context.viewWS, context.normalWS);
		for (int i = 0; i < GetLightCount(context); i++)
		{
			LightSample light = GetLight(i, context);
			float facing = saturate(dot(context.normalWS, light.direction));
			diffuse += light.color * facing;
			float highlight = pow(saturate(dot(reflected, light.direction)), power);
			glints += light.color * (facing * highlight);
		}
		float3 sky = reflectionTint.rgb * (0.25 + SampleReflection(context, roughness));
		float3 water = lerp(color.rgb * diffuse, sky, fresnel) + glints;
		// The copied background already includes its own fog.
		water = ApplySurfaceFog(water, context);
		float opacity = lerp(color.a, 1, fresnel);
		if (HasSceneColor() && distortion > 0)
		{
			float2 uv = GetScreenUV(input.position.xy);
			float2 warped = uv + mul((float3x3)LS_MATRIX_V, context.normalWS).xy * distortion;
			if (SampleSceneDepth(warped) <= input.position.z) warped = uv;
			water = lerp(SampleSceneColor(warped).rgb, water, opacity);
			opacity = 1;
		}
		return float4(water, opacity * SoftIntersection(input.position, shoreFade));
	}
	ENDHLSL
}
