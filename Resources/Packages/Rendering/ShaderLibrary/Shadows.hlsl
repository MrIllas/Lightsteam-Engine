#ifndef LIGHTSTEAM_SHADOWS_INCLUDED
#define LIGHTSTEAM_SHADOWS_INCLUDED

#include "ShaderLibrary/Visibility.hlsl"

float LS_SoftShadow(int tile, float2 uv, float reference, float2 lower, float2 upper)
{
	// No point of the search or the final filter may cross a tile boundary.
	const float2 disk[12] = {
		float2(.12, .08), float2(-.28, .23), float2(.04, -.44), float2(.32, .41),
		float2(-.58, -.1), float2(.55, -.35), float2(-.18, .69), float2(-.34, -.69),
		float2(.79, .29), float2(-.82, .34), float2(.4, -.85), float2(.29, .93)};
	float search = LS_Detail.z * LS_Shadow.y;
	float2 planes = LS_ShadowControl[tile].zw;
	bool ortho = LS_ShadowRect[tile].w > 0;
	float separation = planes.y - planes.x;
	float blockers = 0;
	float total = 0;
	[loop] for (int i = 0; i < 12; ++i)
	{
		float2 p = clamp(uv + disk[i] * search, lower, upper);
		float z = LS_ShadowAtlas.SampleLevel(LS_ShadowSampler, p, 0);
		if (z < reference)
		{
			total += ortho ? z * separation : planes.x * planes.y / max(planes.y - z * separation, 1e-6);
			blockers++;
		}
	}
	float receiver = ortho ? reference * separation : planes.x * planes.y / max(planes.y - reference * separation, 1e-6);
	float gap = max(0, receiver - total / max(1, blockers));
	float ratio = ortho ? gap * .5 : gap / max(.01, receiver - gap);
	float radius = blockers > 0 ? max(.85 * LS_Shadow.y, search * saturate(ratio)) : LS_Shadow.y;
	float lit = 0;
	[loop] for (int j = 0; j < 12; ++j)
	{
		float2 p = clamp(uv + disk[j] * radius, lower, upper);
		lit += step(reference, LS_ShadowAtlas.SampleLevel(LS_ShadowSampler, p, 0));
	}
	return lerp(1, lit / 12, saturate(LS_ShadowSettings[tile].z));
}

float LS_CompareShadow(int tile, float3 projected)
{
	float4 rect = LS_ShadowRect[tile];
	float2 uv = rect.xy + (projected.xy * .5 + .5) * rect.z;
	float stepSize = LS_Shadow.y;
	float2 limit = rect.xy + rect.z - stepSize * .5;
	float reference = projected.z - LS_ShadowSettings[tile].y;
	if (LS_ShadowControl[tile].x < 0.5)
	{
		float2 pos = clamp(uv, rect.xy + stepSize * .5, limit);
		float depth = LS_ShadowAtlas.SampleLevel(LS_ShadowSampler, pos, 0);
		return lerp(1, step(reference, depth), saturate(LS_ShadowSettings[tile].z));
	}
	if (LS_ExtendedLighting && LS_Detail.z > 0) return LS_SoftShadow(tile, uv, reference, rect.xy + stepSize * .5, limit);
	// Quadratic weights move continuously as the projected point crosses a texel.
	float2 phase = frac(uv / stepSize) - 0.5;
	float2 left = 0.5 * (0.5 - phase) * (0.5 - phase);
	float2 right = 0.5 * (0.5 + phase) * (0.5 + phase);
	float3 weightsX = float3(left.x, 1 - left.x - right.x, right.x);
	float3 weightsY = float3(left.y, 1 - left.y - right.y, right.y);
	float total = 0;
	[unroll] for (int y = 0; y < 3; y++)
	{
		[unroll] for (int x = 0; x < 3; x++)
		{
			float2 pos = clamp(uv + (float2(x - 1, y - 1) - phase) * stepSize, rect.xy + stepSize * .5, limit);
			float depth = LS_ShadowAtlas.SampleLevel(LS_ShadowSampler, pos, 0);
			total += weightsX[x] * weightsY[y] * step(reference, depth);
		}
	}
	return lerp(1, total, saturate(LS_ShadowSettings[tile].z));
}

#ifndef LS_DISABLE_RAYS

#include "RayTracing/Rays.hlsl"

#endif
float GetShadowVisibility(LightingContext context, uint id)
{
#if LS_PASS == 1
	return 1;
#else
	if (LS_ObjectSettings.w > 0) return 1;
#ifndef LS_DISABLE_RAYS
	[branch] if (LS_ExtendedLighting && LS_RaySettings.x > 0 && id && any(LS_RayLights == id))
	{
		float coverage;
		float4 occluded = LS_RayLighting(context, 0, coverage);
		if (coverage > .5) return 1 - dot(occluded, float4(LS_RayLights == id));
	}
#endif
	if (LS_Shadow.x < 0.5) return 1;
	float eyeDepth = abs(mul(LS_MATRIX_V, float4(context.positionWS, 1)).z);
	float visibility = 1;
	float blend = 1;
	for (int tile = 0; tile < int(LS_Shadow.x); ++tile)
	{
		float4 settings = LS_ShadowSettings[tile];
		if (uint(settings.x) != id || eyeDepth > LS_ShadowControl[tile].y) continue;
		float split = LS_ShadowRect[tile].w;
		if (split > 0 && eyeDepth > split) continue;
		float3 receiver = context.positionWS + context.normalWS * settings.w;
		float4 clipPosition = mul(LS_ShadowVP[tile], float4(receiver, 1));
		if (clipPosition.w <= 0) continue;
		float3 projected = clipPosition.xyz / clipPosition.w;
		if (any(abs(projected.xy) > 1.00001) || projected.z < 0 || projected.z > 1) continue;
		visibility = lerp(visibility, LS_CompareShadow(tile, projected), blend);
		if (split <= 0)
		{
			float fade = saturate((eyeDepth / max(LS_ShadowControl[tile].y, 1e-5) - 0.9) * 10);
			return lerp(visibility, 1, fade);
		}
		if (eyeDepth <= split * .9) return visibility;
		blend = saturate((eyeDepth / split - .9) * 10);
		if (tile + 1 >= int(LS_Shadow.x) || LS_ShadowSettings[min(tile + 1, 27)].x != settings.x)
			return lerp(visibility, 1, blend);
	}
	return visibility;
#endif
}

#endif
