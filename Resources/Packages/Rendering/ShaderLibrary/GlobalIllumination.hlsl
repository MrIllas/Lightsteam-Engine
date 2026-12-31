#ifndef LIGHTSTEAM_GLOBAL_ILLUMINATION_INCLUDED
#define LIGHTSTEAM_GLOBAL_ILLUMINATION_INCLUDED

#include "ShaderLibrary/Medium.hlsl"

// For explicit vertex shaders. Surface shaders pass the result to the fragment automatically.
float2 GetLightmapUV(float2 uv, float2 uv1, uint vertexID)
{
	if (LS_Indirect.w >= 0) return -1;
	float2 chart = LS_Indirect.w == -1 ? uv : uv1;
	[branch] if (LS_Indirect.w == -3)
	{
		uint count, stride;
		LS_BakeCoordinates.GetDimensions(count, stride);
		if (vertexID >= count) return -1;
		chart = LS_BakeCoordinates[vertexID];
	}
	return chart * LS_LightmapST.xy + LS_LightmapST.zw;
}

bool HasBakedDiffuse(LightingContext context)
{
	return LS_Indirect.w > 0 || (LS_Indirect.w < 0 && context.lightmapUV.x >= 0);
}

float4 LS_DiffuseProbe(LightingContext context)
{
	uint code = uint(LS_Indirect.w);
	uint3 extent = uint3(code, code >> 8, code >> 16) & 255u;
	float3 cell = (context.positionWS - LS_LightmapST.xyz) * LS_Indirect.xyz;
	float3 coord = clamp(cell, 0, float3(extent));
	float3 outside = abs(cell - coord);
	float fade = saturate(1 - max(outside.x, max(outside.y, outside.z)));
	if (fade <= 0) return 0;
	uint lo = min(uint(coord.z), extent.z - 1);
	uint2 slices = uint2(lo, lo + 1);
	uint width, height;
	LS_Lightmap.GetDimensions(width, height);
	uint columns = width / (extent.x + 1);
	uint2 rows = slices / columns;
	uint2 cols = slices - rows * columns;
	float2 size = float2(extent.xy) + 1;
	float2 uv0 = (float2(cols.x, rows.x) * size + coord.xy + .5) / float2(width, height);
	float2 uv1 = (float2(cols.y, rows.y) * size + coord.xy + .5) / float2(width, height);
	float4 a = LS_Lightmap.SampleLevel(LS_EnvironmentSampler, uv0, 0);
	float4 b = LS_Lightmap.SampleLevel(LS_EnvironmentSampler, uv1, 0);
	float4 indirect = lerp(a, b, coord.z - lo) * fade;
	return float4(indirect.rgb * LS_LightmapST.w, indirect.a);
}

float3 LS_EnvironmentRadiance(float3 base, float3 positionWS, float3 direction, float blur)
{
	if (LS_WorldSun.w > 1) base += LS_SunGlow(direction, LS_WorldSun.xyz, LS_WorldRadiance.rgb, blur);
	[branch] if (!LS_ExtendedLighting || !any(LS_WorldSky.xy > 0)) return base;
	float transmission;
	// Trace the cloud layer only once per visible sky pixel. Materials estimate
	// its optical depth with the same three density samples as sun shadows.
	float4 sky = LS_WorldSky;
	if (LS_CloudLayer.y > 0) sky.y = 0;
	float3 rgb = LS_SkyRadiance(base, direction, LS_WorldSun.xyz, LS_WorldRadiance.rgb, sky, blur,
		positionWS, float4(LS_CloudLayer.x, 0, 0, 0), transmission);
	if (LS_CloudLayer.y <= 0 || LS_WorldSky.y <= 0) return rgb;
	float2 interval = LS_CloudInterval(positionWS, direction, LS_CloudLayer, 30000);
	if (interval.y <= interval.x) return rgb;
	float stepSize = (interval.y - interval.x) / 3;
	float density = 0;
	[loop] for (int i = 0; i < 3; ++i)
	{
		float3 p = positionWS + direction * (interval.x + (i + .5) * stepSize);
		density += LS_CloudDensity(p, LS_WorldSky, LS_CloudLayer, .15);
	}
	float cloud = 1 - exp(-.054 * density * stepSize);
	cloud = lerp(cloud, LS_WorldSky.y, blur * blur);
	float3 light = LS_WorldSun.w > 0 ? LS_WorldRadiance.rgb : 1;
	return lerp(rgb, rgb * .18 + light * (.24 + .38 * saturate(LS_WorldSun.y)), cloud);
}

float3 LS_SkyDiffuse(LightingContext context)
{
	float intensity = LS_EnvironmentSettings.z;
	if (intensity <= 0) return GetAmbientLight();
	[branch] if (LS_ExtendedLighting && LS_WorldSky.x > 0)
	{
		// Cosine-convolved sky radiance. The sun disk is a separate direct light.
		float3 n = context.normalWS;
		float4 linearTerms = float4(n, 1);
		float4 quadratic = n.xyzz * n.yzzx;
		float3 light = LS_SkyIrradiance[6].rgb * (n.x * n.x - n.y * n.y);
		[unroll] for (int i = 0; i < 3; ++i)
		{
			light[i] += dot(LS_SkyIrradiance[i], linearTerms) + dot(LS_SkyIrradiance[i + 3], quadratic);
		}
		return max(0, light) * intensity * LS_EnvironmentTint.rgb;
	}
	uint width, height, levels;
	LS_Environment.GetDimensions(0, width, height, levels);
	float lod = min(levels - 1.0, max(1.0, levels - 5.0));
	float2 uv = LS_PanoramaUV(context.normalWS, LS_EnvironmentSettings.xy, lod, height);
	float3 base = LS_Environment.SampleLevel(LS_EnvironmentSampler, uv, lod).rgb;
	return LS_EnvironmentRadiance(base, context.positionWS, context.normalWS, 1) * intensity * LS_EnvironmentTint.rgb;
}

// Alpha reports baked coverage. Share the remaining environment sample with
// live probes, so mixed volumes still evaluate the sky at most once.
float4 LS_BakedDiffuse(LightingContext context)
{
	if (LS_Indirect.w == 1) return LS_Indirect;
	[branch] if (LS_Indirect.w > 1) return LS_DiffuseProbe(context);
	if (LS_Indirect.w < 0 && context.lightmapUV.x >= 0)
	{
		// The atlas contains E / pi, before receiver albedo. Don't sample across chart borders.
		uint width, height;
		LS_Lightmap.GetDimensions(width, height);
		float2 inset = 0.5 / float2(width, height);
		float2 uv = clamp(context.lightmapUV, LS_LightmapST.zw + inset, LS_LightmapST.zw + LS_LightmapST.xy - inset);
		return float4(LS_Lightmap.SampleLevel(LS_EnvironmentSampler, uv, 0).rgb * LS_Indirect.rgb, 1);
	}
	return 0;
}

// Directional irradiance and sky visibility share the same first-order basis.
float4 LS_DirectionalProbe(LightsteamIrradianceProbe probe, float3 normal)
{
	float4 x = float4(probe.direction & 1023u) - 511;
	float4 y = float4((probe.direction >> 10) & 1023u) - 511;
	float4 z = float4((probe.direction >> 20) & 1023u) - 511;
	float4 response = max(0, 1 + (x * normal.x + y * normal.y + z * normal.z) * (2.0 / 511.0));
	return float4(probe.light.rgb, probe.light.w - 1) * response;
}

float LS_SampleIrradiance(LightingContext context, float4 grid, int start, int3 size, out float4 sum)
{
	sum = 0;
	if (grid.w <= 0) return 0;
	float3 cell = (context.positionWS - grid.xyz) * grid.w + .04 * context.normalWS;
	float3 extent = float3(size - 1);
	float3 edge = min(cell, extent - cell);
	float fade = saturate(3 * min(edge.x, min(edge.y, edge.z)));
	if (fade <= 0) return 0;
	int3 base = int3(floor(cell));
	float3 t = cell - base;
	float total = 0;
	[loop] for (int i = 0; i < 8; ++i)
	{
		int3 corner = int3(i & 1, (i >> 1) & 1, i >> 2);
		int3 index = base + corner;
		LightsteamIrradianceProbe probe = LS_GIProbes[start + index.x + size.x * (index.y + size.y * index.z)];
		if (probe.light.w < 1) continue;
		float3 delta = t - corner;
		float3 distance = lerp(probe.negative.xyz, probe.positive.xyz, step(0, delta));
		float3 visibility = saturate((distance - abs(delta)) * 16 + .6);
		float3 weight = lerp(1 - t, t, corner) * visibility;
		// Near diagonal partitions, axial visibility alone can admit radiance
		// from the other side. Only apply the octant test near its ray direction.
		uint packed = uint(delta.z >= 0 ? probe.positive.w : probe.negative.w);
		uint shift = (delta.x >= 0 ? 4u : 0u) + (delta.y >= 0 ? 8u : 0u);
		float diagonal = ((packed >> shift) & 15u) * .125;
		float3 direction = LS_Unit(delta);
		float aligned = smoothstep(.83, .98, dot(abs(direction), .577350269.xxx));
		float blocked = saturate((length(delta) - diagonal - .06) * 12);
		float facing = saturate(.6 - .4 * dot(context.normalWS, direction));
		float w = weight.x * weight.y * weight.z * facing * facing * (1 - aligned * blocked);
		sum += LS_DirectionalProbe(probe, context.normalWS) * w;
		total += w;
	}
	if (total <= 1e-5) return 0;
	sum /= total;
	return fade;
}

float3 LS_ProbeDiffuse(LightingContext context)
{
	// Fine volumes take precedence. Blend only the remaining weight into the
	// coarse grid or bake, with one environment lookup for all live samples.
	float4 total = 0;
	float remaining = 1;
	int volumes = LS_ExtendedLighting && LS_GIGrid.w > 0 ? 3 : 0;
	[loop] for (int i = 0; i < volumes && remaining > 0; ++i)
	{
		float4 sampleLight;
		float coverage;
		if (i < 2)
		{
			if (LS_GIVolumes[i].w <= 0) continue;
			coverage = LS_SampleIrradiance(context, LS_GIVolumes[i], 100 + i * 27, int3(3, 3, 3), sampleLight);
		}
		else coverage = LS_SampleIrradiance(context, LS_GIGrid, 0, int3(5, 4, 5), sampleLight);
		total += sampleLight * (coverage * remaining);
		remaining *= 1 - coverage;
	}
	float3 result = total.rgb * LS_WorldRadiance.w;
	if (remaining > 0)
	{
		float4 baked = LS_BakedDiffuse(context);
		result += baked.rgb * remaining;
		total.a += (1 - baked.a) * remaining;
	}
	if (total.a > 0) result += saturate(total.a) * LS_SkyDiffuse(context);
	return result;
}

float3 GetUnoccludedIndirectDiffuse(LightingContext context)
{
	float3 base = LS_ProbeDiffuse(context);
#ifndef LS_DISABLE_RAYS
	[branch] if (LS_ExtendedLighting && LS_RaySettings.z > 0)
	{
		float coverage;
		float4 bounce = LS_RayLighting(context, 1, coverage);
		base = base * (1 - coverage * bounce.a) + bounce.rgb * (coverage * LS_RaySettings.z);
	}
#endif
	return base;
}

float3 GetIndirectDiffuse(LightingContext context)
{
	return GetUnoccludedIndirectDiffuse(context) * GetAmbientOcclusion(context);
}

float3 ShadeDiffuse(LightingContext context)
{
	return GetIndirectDiffuse(context) + LS_DirectDiffuse(context);
}

// Indirect maps already include the Lambert factor. Normalize only the live lights.
float3 ShadeLambert(LightingContext context)
{
	return GetIndirectDiffuse(context) + GetDirectDiffuse(context);
}

#endif
