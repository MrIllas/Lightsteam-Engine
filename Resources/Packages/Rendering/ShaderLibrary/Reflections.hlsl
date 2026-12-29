#ifndef LIGHTSTEAM_REFLECTIONS_INCLUDED
#define LIGHTSTEAM_REFLECTIONS_INCLUDED

#include "ShaderLibrary/GlobalIllumination.hlsl"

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

float3 LS_SpecularMap(Texture2D<float4> image, float3 direction, float2 rotation, float roughness)
{
	uint width, height, levels;
	image.GetDimensions(0, width, height, levels);
	float lod = min(levels - 1.0, saturate(roughness) * max(1.0, levels - 6.0));
	float2 uv = LS_PanoramaUV(direction, rotation, lod, height);
	return image.SampleLevel(LS_EnvironmentSampler, uv, lod).rgb;
}

// Intersect the reflected ray with the room. Sample from the center where the
// panorama was recorded. Probe directions are world aligned even if the sky rotates.
float4 LS_LocalReflection(Texture2D<float4> image, int index, float3 position, float3 direction,
	float roughness, out float proximity)
{
	proximity = 0;
	float4 center = LS_ProbeCenter[index];
	float4 box = LS_ProbeExtents[index];
	float3 offset = position - center.xyz;
	float3 margin = box.xyz - abs(offset);
	float distance = min(margin.x, min(margin.y, margin.z));
	if (distance <= 0 || center.w <= 0) return 0;
	float fade = box.w > 0 ? saturate(distance / box.w) : 1;
	float3 relative = margin / max(box.xyz, 1e-6);
	proximity = min(relative.x, min(relative.y, relative.z));
	float4 plane = LS_ProbePlane[index];
	if (LS_ExtendedLighting && dot(plane.xyz, plane.xyz) > .5)
	{
		// Project only fragments on the selected plane. Nearby meshes keep their own probes.
		float height = dot(offset, plane.xyz);
		if (abs(height) > plane.w) return 0;
		float4 clip = mul(LS_ProbeProjection[index], float4(position - height * plane.xyz, 1));
		if (clip.w <= 0 || any(abs(clip.xy) >= clip.w)) return 0;
		float2 uv = clip.xy * (.5 / clip.w) + .5;
		fade *= saturate((.85 - roughness) * 2);
		float3 color = image.SampleLevel(LS_EnvironmentSampler, clamp(uv, .002, .998), 0).rgb;
		return float4(color * center.w * fade, fade);
	}
	float3 signs = lerp(-1.0.xxx, 1.0.xxx, step(0, direction));
	float3 exitTime = (box.xyz - offset * signs) / max(abs(direction), 1e-8);
	float3 hit = offset + direction * min(exitTime.x, min(exitTime.y, exitTime.z));
	float3 color = LS_ExtendedLighting && plane.w < 0 ? LS_LiveProbe(image, hit, roughness) :
		LS_SpecularMap(image, LS_Unit(hit), float2(1, 0), roughness);
	color *= center.w;
	return float4(color * fade, fade);
}

float4 LS_Reflection(LightingContext context, float roughness)
{
	float3 direction = reflect(-context.viewWS, context.normalWS);
	float4 result = 0;
	float primaryWeight = 0;
	if (LS_ProbeCenter[0].w > 0)
		result = LS_LocalReflection(LS_PrimaryProbe, 0, context.positionWS, direction, roughness, primaryWeight);
	bool blend = LS_LightCount.z != 0;
	if ((blend || result.a < 1) && LS_ProbeCenter[1].w > 0)
	{
		float secondaryWeight;
		float4 secondary = LS_LocalReflection(LS_SecondaryProbe, 1, context.positionWS, direction, roughness, secondaryWeight);
		if (blend && result.a > 0 && secondary.a > 0)
		{
			// Equal-priority volumes blend by distance from their nearest face.
			// Preserve the remaining sky weight at their outer fade boundaries.
			float coverage = 1 - (1 - result.a) * (1 - secondary.a);
			float4 weighted = result * primaryWeight + secondary * secondaryWeight;
			result = weighted * (coverage / max(weighted.a, 1e-8));
		}
		else result += (1 - result.a) * secondary;
	}
	if (result.a < 1 && LS_EnvironmentSettings.w > 0)
	{
		float3 sky = LS_SpecularMap(LS_Environment, direction, LS_EnvironmentSettings.xy, roughness);
		sky = LS_EnvironmentRadiance(sky, context.positionWS, direction, roughness);
		result.rgb += (1 - result.a) * sky * LS_EnvironmentSettings.w * LS_EnvironmentTint.rgb;
		result.a = 1;
	}
	if (!LS_ExtendedLighting) return result;
	result = LS_ScreenReflection(context, direction, roughness, result);
#ifndef LS_DISABLE_RAYS
	[branch] if (LS_RaySettings.w > 0 && roughness < .7)
	{
		float coverage;
		float4 ray = LS_RayLighting(context, 2, coverage);
		float fade = coverage * (1 - smoothstep(.18, .7, roughness));
		result = result * (1 - fade * ray.a) + ray * fade;
	}
#endif
	return result;
}

float3 SampleReflection(LightingContext context, float roughness)
{
	LS_RequestReflection(roughness);
	return LS_Reflection(context, saturate(roughness)).rgb;
}

#endif
