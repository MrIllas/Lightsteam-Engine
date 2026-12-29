#ifndef LIGHTSTEAM_VISIBILITY_INCLUDED
#define LIGHTSTEAM_VISIBILITY_INCLUDED

#include "ShaderLibrary/Screen.hlsl"

// Integrate the visible arc in a slice through the eye and the surface normal.
// Angle zero faces the eye. The spherical area element contributes sin(theta).
float LS_HorizonIntegral(float angle, float cosine, float sine)
{
	float s, c;
	sincos(2 * angle, s, c);
	return .25 * (cosine * (1 - c) + sine * (2 * angle - s));
}

float LS_GroundTruth(float2 uv, float3 positionWS, float3 normalWS, float2 size, float2 extent)
{
	float3 view = GetViewDirectionWS(positionWS);
	float radius = LS_Occlusion.y;
	int slices = LS_Occlusion.z >= 12 ? 3 : 2;
	int steps = max(1, int(round(LS_Occlusion.z / (2 * slices))));
	float sum = 0;
	float unblocked = 0;
	[loop] for (int slice = 0; slice < slices; ++slice)
	{
		float2 dir;
		sincos((slice + .25) * 3.14159265 / slices, dir.y, dir.x);
		float3 axis = mul(float3(dir, 0), (float3x3)LS_MATRIX_V);
		float3 tangent = LS_Unit(axis - dot(axis, view) * view);
		float cosine = saturate(dot(normalWS, view));
		float sine = dot(tangent, normalWS);
		float tilt = atan2(sine, max(cosine, .00001));
		[unroll] for (int side = -1; side <= 1; side += 2)
		{
			float endAngle = 1.57079633 + side * tilt;
			float horizon = -1;
			[loop] for (int i = 0; i < steps; ++i)
			{
				float t = (i + .6) / steps;
				float2 p = uv + dir * side * extent * (t * t);
				if (any(p <= 0) || any(p >= 1)) break;
				int2 pixel = int2(p * size);
				float z = LS_OcclusionDepth.Load(int3(pixel, 0)).r;
				if (z >= 1) continue;
				float3 delta = ReconstructWorldPosition((pixel + .5) / size, z) - positionWS;
				float d2 = dot(delta, delta);
				if (d2 < 1e-9) continue;
				float sampleCos = (dot(delta, view) - .005 * radius) * rsqrt(d2);
				float attenuation = saturate(1 - d2 / (radius * radius));
				horizon = max(horizon, lerp(-1, sampleCos, attenuation));
			}
			sum += LS_HorizonIntegral(min(endAngle, acos(clamp(horizon, -1, 1))), cosine, side * sine);
			unblocked += LS_HorizonIntegral(endAngle, cosine, side * sine);
		}
	}
	return saturate(1 - LS_Occlusion.x * (1 - sum / max(unblocked, .00001)));
}

float LS_ContactVisibility(float3 origin, float3 normalWS)
{
	float distance = LS_Detail.y;
	if (distance <= 0 || dot(LS_ContactRay.xyz, normalWS) <= 0) return 1;
	float3 start = origin + normalWS * max(.001, distance * .01);
	[loop] for (int i = 1; i <= 12; ++i)
	{
		float t = i / 12.0;
		float3 probe = start + LS_ContactRay.xyz * (t * distance);
		float4 clip = mul(LS_MATRIX_VP, float4(probe, 1));
		if (clip.w <= 0) break;
		float3 ndc = clip.xyz / clip.w;
		if (any(abs(ndc.xy) >= 1) || ndc.z <= 0 || ndc.z >= 1) break;
		float2 uv = ndc.xy * .5 + .5;
		float depth = LS_OcclusionDepth.SampleLevel(LS_ShadowSampler, uv, 0).r;
		float gap = LinearEyeDepth(ndc.z) - LinearEyeDepth(depth);
		if (gap > distance * .007 && gap < distance * .18)
			return max(smoothstep(.72, 1, t), smoothstep(.91, 1, max(abs(ndc.x), abs(ndc.y))));
	}
	return 1;
}

float LS_ComputeOcclusion(float2 uv, float3 positionWS, float3 normalWS, float eye, float2 size)
{
	float radius = LS_Occlusion.y;
	float scale = LS_Style.y > .5 ? 1 : max(.001, eye);
	float2 extent = .5 * radius * abs(float2(LS_MATRIX_P[0][0], LS_MATRIX_P[1][1])) / scale;
	if (extent.y * size.y < 1 || LS_Occlusion.x <= 0) return 1;
	if (LS_ExtendedLighting && LS_Detail.x > 0) return LS_GroundTruth(uv, positionWS, normalWS, size, extent);
	// Both quality paths evaluate the same stable spiral against full-resolution depth.
	float obscurance = 0;
	float2 dir = float2(1, 0);
	int count = int(LS_Occlusion.z);
	[loop]
	for (int i = 0; i < count; ++i)
	{
		float2 sampleUV = uv + dir * extent * ((i + .5) / count);
		dir = float2(-.737369 * dir.x - .67549 * dir.y, .67549 * dir.x - .737369 * dir.y);
		if (any(sampleUV <= 0) || any(sampleUV >= 1)) continue;
		int2 pixel = int2(sampleUV * size);
		float depth = LS_OcclusionDepth.Load(int3(pixel, 0)).x;
		if (depth >= 1) continue;
		float3 delta = ReconstructWorldPosition((pixel + .5) / size, depth) - positionWS;
		float d2 = max(dot(delta, delta), 1e-8);
		float cosine = saturate((dot(normalWS, delta) - .01 * radius) * rsqrt(d2) - .05);
		obscurance += cosine * saturate(1 - d2 / (radius * radius));
	}
	return saturate(1 - 2 * LS_Occlusion.x * obscurance / count);
}

float LS_Visibility(LightingContext context, bool contact)
{
	if (!contact && LS_Occlusion.x <= 0) return 1;
	float2 uv = GetScreenUV(context.pixelPosition);
	float eye = abs(mul(LS_MATRIX_V, float4(context.positionWS, 1)).z);
	if (LS_SceneInputs.z == 0 && contact) return LS_ContactVisibility(context.positionWS, context.normalWS);
	if (LS_SceneInputs.z == 0)
		return LS_ComputeOcclusion(uv, context.positionWS, context.normalWS, eye, LS_Raster.zw);

	// Half-resolution texels carry both visibility and linear depth. Reject the
	// far side of a silhouette before interpolation, including uncovered sky.
	float2 size = ceil(LS_Raster.zw * .5);
	float2 p = uv * size - .5;
	float2 f = frac(p);
	float tolerance = max(.0015 * eye, .25 * LS_Occlusion.y);
	float total = 0;
	float weight = 0;
	[unroll]
	for (int i = 0; i < 4; ++i)
	{
		int2 offset = int2(i & 1, i >> 1);
		int2 pixel = clamp(int2(floor(p)) + offset, 0, int2(size) - 1);
		float3 tap = LS_OcclusionDepth.Load(int3(pixel, 0)).xyz;
		float2 bilinear = lerp(1 - f, f, float2(offset));
		float w = tap.y > 0 ? saturate(1 - abs(tap.y - eye) / tolerance) : 0;
		w *= bilinear.x * bilinear.y;
		total += (contact ? tap.z : tap.x) * w;
		weight += w;
	}
	return weight > 1e-5 ? total / weight : 1;
}

float GetAmbientOcclusion(LightingContext context)
{
	return LS_Visibility(context, false);
}

#endif
