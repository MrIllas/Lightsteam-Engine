Shader "Custom/SolarDissolve"
{
	Properties
	{
		[BaseColor] shell ("Shell", Color) = (0.18, 0.46, 0.82, 1)
		[Cutoff] threshold ("Dissolve", Range(0, 1)) = 0.52
		edgeLight ("Hot edge", Color) = (2.1, 1.1, 0.37, 1)
	}

	Cull Off
	HLSLPROGRAM
	#pragma surface Shade
	#pragma raySurface SolarHit
	#include "Lightsteam.hlsl"

	float4 shell, edgeLight;
	float threshold;

	// Use a periodic longitude to keep the seam closed on a sphere.
	float Coverage(float2 uv)
	{
		float phase = GetTime() * 1.35;
		float longitude = uv.x * 6.2831853;
		float wave = sin(6 * longitude + 12 * uv.y + phase);
		float detail = sin(13 * longitude - 30 * uv.y - phase * 1.4);
		return saturate(uv.y + 0.16 * wave + 0.05 * detail + 0.18 * cos(phase));
	}

	float3 Corona(float coverage)
	{
		return edgeLight.rgb * (1 - smoothstep(0, 0.055, abs(coverage - threshold)));
	}

	void SolarHit(SurfaceVertex vertex, inout RaySurface surface)
	{
		float coverage = Coverage(vertex.uv);
		surface.tint.a *= coverage;
		surface.emission += Corona(coverage);
	}

	float4 Shade(SurfaceInput input, LightingContext context)
	{
		float coverage = Coverage(input.uv);
		clip(shell.a * coverage - threshold);
		float3 color = shell.rgb * ShadeDiffuse(context) + Corona(coverage);
		return float4(color, 1);
	}
	ENDHLSL
}
