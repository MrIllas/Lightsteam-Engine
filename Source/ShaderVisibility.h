#pragma once
#include <string>

namespace InEngineShaders
{
	inline const std::string visibility = R"(
float3 LS_CubeTap(Texture2D<float4> image, float3 direction, float inset)
{
	float3 axis = abs(direction);
	int major = axis.x > max(axis.y, axis.z) ? 0 : (axis.y > axis.z ? 1 : 2);
	int face = major * 2 + (direction[major] < 0 ? 1 : 0);
	float3 front = 0;
	front[major] = sign(direction[major]);
	float3 up = major == 1 ? float3(0, 0, 1) : float3(0, 1, 0);
	float2 uv = float2(dot(direction, cross(front, up)), dot(direction, up));
	uv = clamp(uv * (.5 / max(1e-6, axis[major])) + .5, inset, 1 - inset);
	uv = (uv + float2(face % 3, face / 3)) / float2(3, 2);
	return image.SampleLevel(LS_EnvironmentSampler, uv, 0).rgb;
}

float3 LS_LiveProbe(Texture2D<float4> image, float3 direction, float roughness)
{
	// Filter in direction space so broad lobes cross cube faces instead of
	// clamping to an unrelated texel at the atlas edge.
	uint w, h;
	image.GetDimensions(w, h);
	float inset = 1.0 / h;
	float3 n = LS_Unit(direction);
	float3 result = LS_CubeTap(image, n, inset);
	if (roughness < .07) return result;
	float3 axis = abs(n.y) < .99 ? float3(0, 1, 0) : float3(1, 0, 0);
	float3 tangent = normalize(cross(axis, n));
	float3 bitangent = cross(n, tangent);
	float weight = 1;
	float alpha = roughness * roughness;
	[loop] for (int i = 0; i < 12; ++i)
	{
		float u = (i + .5) / 12;
		float slope = alpha * sqrt(u / (1 - u));
		float cosine = (1 - slope * slope) / (1 + slope * slope);
		if (cosine <= 0) break;
		float angle = i * 2.39996323;
		float3 radial = tangent * cos(angle) + bitangent * sin(angle);
		float3 d = n * cosine + radial * sqrt(saturate(1 - cosine * cosine));
		result += LS_CubeTap(image, d, inset) * cosine;
		weight += cosine;
	}
	return result / weight;
}

[[vk::binding(11, 0)]] Texture2D<float4> LS_DepthRange;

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

// The first hierarchy level stores conservative min/max linear depth in 4x4 cells.
// Advance along the projected segment. Only cells intersecting its depth interval
// require pixel tests. Misses leave box-projected probes and sky intact.
float4 LS_ScreenReflection(LightingContext context, float3 direction, float roughness, float4 fallback)
{
	if (LS_Detail.w <= 0 || roughness >= .7 || !HasSceneDepth() || !HasSceneColor()) return fallback;
	float3 start = context.positionWS + context.normalWS * .015;
	float4 a = mul(LS_MATRIX_VP, float4(start, 1));
	float4 b = mul(LS_MATRIX_VP, float4(start + direction * 45, 1));
	if (b.z < 0) b = lerp(a, b, .999 * a.z / max(.0001, a.z - b.z));
	if (a.w <= 0 || b.w <= 0 || a.z <= 0) return fallback;
	float3 ndc = a.xyz / a.w;
	float3 ray = b.xyz / b.w - ndc;
	float2 pixels = ray.xy * .5 * LS_Raster.zw;
	float span = max(abs(pixels.x), abs(pixels.y));
	if (span < 3) return fallback;
	float2 stepXY = pixels / span;
	float2 origin = (ndc.xy * .5 + .5) * LS_Raster.zw;
	float slope = ray.z / span;
	float travel = 2;
	int height = int(LS_Raster.w);
	int h4 = (height + 3) / 4;
	int h16 = (height + 15) / 16;
	int h64 = (height + 63) / 64;
	int4 rows = int4(0, h4, h4 + h16, h4 + h16 + h64);
	int level = 0;
	[loop] for (int i = 0; i < 128 && travel < span; ++i)
	{
		float2 p = origin + stepXY * travel;
		if (any(p < 0) || any(p >= LS_Raster.zw)) break;
		float z = ndc.z + travel * slope;
		if (z <= 0 || z >= 1) break;
		float eye = LinearEyeDepth(z);
		int scale = int(4u << uint(level * 2));
		int2 cell = int2(p) / scale;
		cell.y += rows[level];
		float2 range = LS_DepthRange.Load(int3(cell, 0)).rg;
		float2 edge = scale * (floor(p / scale) + step(0, stepXY));
		float2 runs = abs(edge - p) / max(abs(stepXY), .00001);
		float run = max(1, min(runs.x, runs.y) + .01);
		float endDepth = LinearEyeDepth(saturate(z + run * slope));
		float thickness = .04 + .008 * eye;
		if (max(eye, endDepth) < range.x - thickness || min(eye, endDepth) > range.y + thickness)
		{
			travel += run;
			level = min(3, level + 1);
			continue;
		}
		if (level > 0)
		{
			--level;
			continue;
		}
		float depth = LS_OpaqueDepth.Load(int3(int2(p), 0));
		float delta = eye - LinearEyeDepth(depth);
		if (depth < 1 && delta >= 0 && delta < thickness)
		{
			float2 uv = p / LS_Raster.zw;
			float confidence = smoothstep(2, 9, travel) * (1 - smoothstep(.32, .7, roughness));
			confidence *= 1 - smoothstep(.82, 1, max(abs(2 * uv.x - 1), abs(2 * uv.y - 1)));
			confidence *= 1 - smoothstep(.8, 1, travel / span);
			float2 blur = (roughness * roughness * min(28, travel * .15) + .5) / LS_Raster.zw;
			float3 light = 0;
			[unroll] for (int tap = 0; tap < 4; ++tap)
			{
				float2 offset = float2(tap & 1, tap >> 1) * 2 - 1;
				light += SampleSceneColor(uv + offset * blur).rgb;
			}
			return lerp(fallback, float4(light * .25, 1), LS_Detail.w * confidence);
		}
		travel += 1;
	}
	return fallback;
}
)";
}
