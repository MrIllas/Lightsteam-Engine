#pragma once
#include <string>
#include "ShaderAtmosphere.h"
#include "ShaderVisibility.h"
#include "ShaderLayers.h"

namespace InEngineShaders
{
	inline const std::string lighting = R"(
// The optional intact-coverage pass stores an octahedral world normal, a dense
// renderer index and its ink mode. Both integer chunks are exact in FP16.
float4 LS_InkMask(float3 normalWS)
{
	float3 n = normalWS / max(1e-6, dot(abs(normalWS), 1.0.xxx));
	float2 oct = n.xy;
	if (n.z < 0) oct = (1 - abs(n.yx)) * lerp(-1.0.xx, 1.0.xx, step(0, n.xy));
	uint code = uint(LS_ObjectSettings.w);
	return float4(oct, code & 2047u, code >> 11);
}

float4 LS_SelectionMask(float depth, float primary)
{
	if (LS_ObjectSettings.w < 0)
	{
		// Invert the attachment's sRGB conversion to preserve the three ID bytes exactly.
		uint id = uint(-LS_ObjectSettings.w);
		float3 srgb = float3(id & 255u, (id >> 8) & 255u, (id >> 16) & 255u) / 255.0;
		float3 low = srgb / 12.92;
		float3 high = pow((srgb + 0.055) / 1.055, 2.4);
		return float4(lerp(low, high, step(0.04045, srgb)), 1);
	}
	float scaled = depth * 255;
	return float4(primary, 1 - primary, frac(scaled), floor(scaled) / 255);
}

#ifdef LIGHTSTEAM_EXTENDED
[[vk::binding(1, 0)]] ByteAddressBuffer LS_ClusterData;
[[vk::binding(12, 0)]] ByteAddressBuffer LS_RayResults;
[[vk::binding(2, 0)]] Texture2D<float> LS_ShadowAtlas;
[[vk::binding(3, 0)]] SamplerState LS_ShadowSampler;
[[vk::binding(4, 0)]] Texture2D<float4> LS_Environment;
[[vk::binding(5, 0)]] SamplerState LS_EnvironmentSampler;
[[vk::binding(6, 0)]] Texture2D<float4> LS_PrimaryProbe;
[[vk::binding(7, 0)]] Texture2D<float4> LS_SecondaryProbe;
[[vk::binding(8, 0)]] Texture2D<float4> LS_OpaqueColor;
[[vk::binding(9, 0)]] Texture2D<float> LS_OpaqueDepth;
[[vk::binding(10, 0)]] Texture2D<float4> LS_OcclusionDepth;
[[vk::binding(1, 2)]] Texture2D<float4> LS_Lightmap;
[[vk::binding(2, 2)]] StructuredBuffer<float2> LS_BakeCoordinates;

struct LightingContext
{
	float3 positionWS;
	float3 normalWS;
	float3 viewWS;
	float2 pixelPosition;
	float2 lightmapUV;
	uint offset;
	uint count;
	bool clustered;
};

struct LightSample
{
	uint id;
	uint type;
	float3 direction;
	float distance;
	float range;
	float3 sourceColor;
	float distanceAttenuation;
	float coneAttenuation;
	float shadowVisibility;
	float3 color;
	float solidAngle;
};

float3 LS_Unit(float3 v)
{
	return v * rsqrt(max(dot(v, v), 1e-12));
}

float3 GetViewDirectionWS(float3 positionWS)
{
	return LS_Style.y > 0.5 ? LS_MATRIX_V[2].xyz : LS_Unit(_WorldSpaceCameraPos - positionWS);
}

float4 LS_InstanceColor(float4 value)
{
#if LS_PASS == 5
	float4 tint = LS_Instances[LS_Instance].tint;
	if (tint.a >= 0) return tint;
#endif
	return value;
}

int GetSurfaceStyle()
{
	float style = LS_ObjectSettings.x > 0.5 ? LS_ObjectSettings.x - 1 : LS_Style.x;
	return style == 5 ? 5 : 0;
}

float4 SelectionMask(float depth)
{
	return LS_SelectionMask(depth, LS_ObjectSettings.w);
}

// Custom surfaces can supply the width of their reflection lobe during capture.
// The ordinary coverage and ink captures retain their original alpha.
static float LS_CapturedRoughness = 0;
void SetRayRoughness(float roughness)
{
#if LS_PASS == 4
	LS_CapturedRoughness = saturate(roughness);
#endif
}

float4 CaptureMask(float3 normalWS, float alpha)
{
	if (LS_RaySettings.w < 0) return float4(normalWS * .5 + .5, LS_CapturedRoughness);
	if (LS_Style.z > 0) return LS_InkMask(normalWS);
	return float4(normalWS * 0.5 + 0.5, alpha);
}

float2 GetScreenUV(float2 pixelPosition)
{
	return (pixelPosition - LS_Raster.xy) / max(LS_Raster.zw, 1.0);
}

// Inputs are completed images supplied by the pass or the material.
float4 SampleSceneColor(Texture2D<float4> image, SamplerState imageSampler, float2 uv)
{
	return image.SampleLevel(imageSampler, uv, 0);
}

float SampleSceneDepth(Texture2D<float> image, SamplerState imageSampler, float2 uv)
{
	return image.SampleLevel(imageSampler, uv, 0);
}

float3 SampleSceneNormal(Texture2D<float4> image, SamplerState imageSampler, float2 uv)
{
	return LS_Unit(image.SampleLevel(imageSampler, uv, 0).rgb * 2 - 1);
}

float3 ApplyFog(float3 color, float3 fogColor, float eyeDepth, float density)
{
	float transmission = exp(-max(eyeDepth, 0) * max(density, 0));
	return lerp(fogColor, color, transmission);
}

int2 GetLogicalPixel(float2 pixelPosition)
{
	return int2(floor(pixelPosition - LS_Raster.xy));
}

float LinearEyeDepth(float depth)
{
	return abs((LS_MATRIX_P[2][3] - depth * LS_MATRIX_P[3][3]) /
		(depth * LS_MATRIX_P[3][2] - LS_MATRIX_P[2][2]));
}

float3 LS_ViewPosition(float2 uv, float depth)
{
	// Solve xy = origin + slope * z. The z terms include subpixel jitter,
	// and a mirror's oblique depth plane also depends on x and y.
	float2 ndc = uv * 2 - 1;
	float2 scale = rcp(float2(LS_MATRIX_P[0][0], LS_MATRIX_P[1][1]));
	float2 origin = (ndc * LS_MATRIX_P[3][3] - float2(LS_MATRIX_P[0][3], LS_MATRIX_P[1][3])) * scale;
	float2 slope = (ndc * LS_MATRIX_P[3][2] - float2(LS_MATRIX_P[0][2], LS_MATRIX_P[1][2])) * scale;
	float4 plane = LS_MATRIX_P[2] - depth * LS_MATRIX_P[3];
	float denominator = dot(plane.xy, slope) + plane.z;
	float z = -(dot(plane.xy, origin) + plane.w) /
		(abs(denominator) < 1e-8 ? (denominator < 0 ? -1e-8 : 1e-8) : denominator);
	return float3(origin + slope * z, z);
}

float LinearEyeDepth(float depth, float2 uv)
{
	return abs(LS_ViewPosition(uv, depth).z);
}

float3 ReconstructWorldPosition(float2 uv, float depth)
{
	return _WorldSpaceCameraPos + mul(LS_ViewPosition(uv, depth), (float3x3)LS_MATRIX_V);
}

// Completed opaque inputs are scoped to this view. The optional prepass is
// independent, so an opaque shader never samples the attachment it writes.
bool HasSceneColor() { return LS_SceneInputs.x > 0; }
bool HasSceneDepth() { return LS_SceneInputs.y > 0; }

float4 SampleSceneColor(float2 uv)
{
	if (!HasSceneColor()) return 0;
	float4 color = LS_OpaqueColor.SampleLevel(LS_ShadowSampler, saturate(uv), 0);
	color.rgb /= LS_PreExposure();
	return color;
}

float SampleSceneDepth(float2 uv)
{
	if (!HasSceneDepth()) return 1;
	return LS_OpaqueDepth.SampleLevel(LS_ShadowSampler, saturate(uv), 0);
}

float SoftIntersection(float4 position, float distance)
{
	if (!HasSceneDepth() || distance <= 0) return 1;
	float2 uv = GetScreenUV(position.xy);
	float depth = SampleSceneDepth(uv);
	if (depth >= 1) return 1;
	return saturate((LinearEyeDepth(depth, uv) - LinearEyeDepth(position.z, uv)) / distance);
}

// The generated fragment program uses the same BlendMode as its Vulkan pipeline.
[[vk::constant_id(19539)]] const uint LS_FogBlend = 0;
// Vertex lighting and offline evaluation keep the general path by default.
[[vk::constant_id(19540)]] const uint LS_ExtendedLighting = 1;

float3 ApplyHeightFog(float3 color, float3 positionWS, float alpha = 1)
{
	if (LS_Fog.x <= 0) return color;
	float3 ray = positionWS - _WorldSpaceCameraPos;
	float lengthInFog = length(ray);
	float startHeight = _WorldSpaceCameraPos.y;
	if (LS_Style.y > .5)
	{
		lengthInFog = abs(dot(ray, LS_MATRIX_V[2].xyz));
		startHeight = positionWS.y + lengthInFog * LS_MATRIX_V[2].y;
	}
	// Integrate exponential density along the ray. Use the denser endpoint
	// to keep the exponential bounded for long descending rays.
	float height = min(startHeight, positionWS.y);
	float falloff = LS_Fog.z;
	float delta = abs(positionWS.y - startHeight) * falloff;
	float factor = delta < .001 ? 1 - delta * .5 : (1 - exp(-delta)) / delta;
	float density = LS_Fog.x * exp(clamp((LS_Fog.y - height) * falloff, -24, 16));
	float3 fog = LS_FogColor.rgb;
	if (LS_FogBlend == 2) fog *= alpha; // Premultiplied
	if (LS_FogBlend == 3 || LS_FogBlend == 4) fog = 0; // Additive
	if (LS_FogBlend == 5) fog = 1; // Multiply
	return ApplyFog(color, fog, lengthInFog, density * factor);
}

)" + visibility + R"(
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

LightingContext GetLightingContext(float3 positionWS, float3 normalWS, float2 pixelPosition)
{
	LightingContext context;
	context.positionWS = positionWS;
	context.normalWS = LS_Unit(normalWS);
	context.viewWS = GetViewDirectionWS(positionWS);
	context.pixelPosition = pixelPosition;
	context.lightmapUV = -1;
	context.offset = 0;
	context.count = LS_LightCount.x;
	context.clustered = LS_Grid.x > 0;
	if (context.clustered)
	{
		uint2 grid = (uint2)LS_Grid.xy;
		uint2 tile = min(uint2(max(GetLogicalPixel(pixelPosition), 0)) / 16, grid - 1);
		float eye = abs(mul(LS_MATRIX_V, float4(positionWS, 1)).z);
		float nearZ = LS_Grid.z;
		float farZ = LS_Grid.w;
		float t = LS_Style.y > 0.5 ? (eye - nearZ) / (farZ - nearZ) :
			log(max(eye, nearZ) / nearZ) / log(farZ / nearZ);
		uint z = min(uint(saturate(t) * 16), 15u);
		uint cluster = tile.x + grid.x * (tile.y + grid.y * z);
		uint2 span = LS_ClusterData.Load2(8 * cluster);
		context.offset = span.x;
		context.count = span.y;
	}
	return context;
}

int GetLightCount(LightingContext context)
{
	return int(context.count);
}

LightsteamLightData LS_ReadLight(uint index, LightingContext context)
{
	if (!context.clustered)
	{
		return LS_Lights[index];
	}
	uint address = LS_ClusterData.Load(context.offset + 4 * index);
	LightsteamLightData data;
	data.position = asfloat(LS_ClusterData.Load4(address));
	data.direction = asfloat(LS_ClusterData.Load4(address + 16));
	data.color = asfloat(LS_ClusterData.Load4(address + 32));
	data.spot = asfloat(LS_ClusterData.Load4(address + 48));
	return data;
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

// Edge-aware reconstruction of the camera's ray samples. Invalid or disoccluded
// pixels retain the ordinary atlas, probes and sky, including on transparent draws.
float4 LS_RayLighting(LightingContext context, uint component, out float coverage)
{
	coverage = 0;
	float4 sum = 0;
	if (!LS_ExtendedLighting || LS_RaySettings.x <= 0) return sum;
	uint2 grid = uint2(LS_RaySettings.xy);
	float2 uv = GetScreenUV(context.pixelPosition);
	float2 cell = uv * grid - .5;
	float eye = abs(mul(LS_MATRIX_V, float4(context.positionWS, 1)).z);
	float total = 0;
	[unroll] for (int i = 0; i < 4; ++i)
	{
		int2 shift = int2(i & 1, i >> 1);
		int2 pixel = clamp(int2(floor(cell)) + shift, 0, int2(grid) - 1);
		uint offset = uint(pixel.y * grid.x + pixel.x) * 32;
		uint4 data = LS_RayResults.Load4(offset);
		if (!data.w) continue;
		float3 normal = float3(data.y & 255, (data.y >> 8) & 255, (data.y >> 16) & 255) / 127.5 - 1;
		float delta = abs(LinearEyeDepth(asfloat(data.x)) - eye);
		float accept = saturate(1 - delta / max(.004, eye * .009)) * saturate(2 * dot(normal, context.normalWS));
		float2 weights = lerp(1 - frac(cell), frac(cell), shift);
		float weight = weights.x * weights.y * accept;
		float4 sampleValue;
		if (component == 0)
			sampleValue = float4(data.z & 255, (data.z >> 8) & 255, (data.z >> 16) & 255, data.z >> 24) / 255;
		else
		{
			uint2 packed = LS_RayResults.Load2(offset + 8 + component * 8);
			sampleValue = f16tof32(uint4(packed & 65535, packed >> 16));
			sampleValue.rgb *= 256;
		}
		sum += sampleValue * weight;
		total += weight;
	}
	coverage = saturate(total * 4);
	return sum / max(total, 1e-6);
}

float GetShadowVisibility(LightingContext context, uint id)
{
#if LS_PASS == 1
	return 1;
#else
	if (LS_ObjectSettings.w > 0) return 1;
	[branch] if (LS_ExtendedLighting && LS_RaySettings.x > 0 && id && any(LS_RayLights == id))
	{
		float coverage;
		float4 occluded = LS_RayLighting(context, 0, coverage);
		if (coverage > .5) return 1 - dot(occluded, float4(LS_RayLights == id));
	}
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

LightSample LS_EvaluateLight(LightsteamLightData data, LightingContext context)
{
	LightSample result = (LightSample)0;
	result.id = uint(data.spot.w);
	result.type = data.position.w > 0 ? max(1u, uint(data.spot.z)) : 0u;
	result.direction = -data.direction.xyz;
	result.sourceColor = LS_LightRadiance(data);
	result.distanceAttenuation = 1;
	result.coneAttenuation = 1;
	result.shadowVisibility = 1;
	if (data.position.w > 0)
	{
		float3 offset = data.position.xyz - context.positionWS;
		float distanceSq = dot(offset, offset);
		float squared = max(distanceSq, 0.0001);
		result.direction = offset * rsqrt(max(distanceSq, 1e-12));
		result.distance = sqrt(distanceSq);
		result.range = data.color.w;
		float ratio = squared / max(data.color.w * data.color.w, 1e-10);
		float fade = saturate(1 - ratio * ratio);
		float cone = saturate(dot(-result.direction, data.direction.xyz) * data.spot.x + data.spot.y);
		result.distanceAttenuation = fade * fade / squared;
		result.coneAttenuation = cone * cone;
		[branch] if (LS_ExtendedLighting && result.type == 3)
		{
			float projected = LS_Rectangle(data, offset, result.direction);
			result.solidAngle = projected * data.spot.x * data.spot.y;
			result.distanceAttenuation = fade * fade * projected;
			result.coneAttenuation = 1;
		}
	}
	// Clusters conservatively include lights beyond their range or cone.
	[branch] if (data.direction.w >= 0 && result.distanceAttenuation > 0 && result.coneAttenuation > 0)
	{
		result.shadowVisibility = GetShadowVisibility(context, result.id);
	}
	if (LS_ExtendedLighting && LS_Detail.y > 0 && result.id == LS_LightCount.y && LS_ObjectSettings.w <= 0)
		result.shadowVisibility = min(result.shadowVisibility, LS_Visibility(context, true));
	if (LS_ExtendedLighting && LS_CloudLayer.z > 0 && result.type == 0 && result.id == LS_LightCount.y)
	{
		float visibility = LS_CloudTransmission(context.positionWS, result.direction, LS_WorldSky, LS_CloudLayer);
		result.shadowVisibility *= lerp(1, visibility, LS_CloudLayer.z);
	}
	result.color = result.sourceColor * result.distanceAttenuation * result.coneAttenuation * result.shadowVisibility;
	return result;
}

LightSample GetLight(int index, LightingContext context)
{
	if (index < 0 || uint(index) >= context.count) return (LightSample)0;
	return LS_EvaluateLight(LS_ReadLight(index, context), context);
}

bool TryGetMainLight(LightingContext context, out LightSample light)
{
	for (int i = 0; i < GetLightCount(context); i++)
	{
		// Avoid sampling a shadow map for every rejected candidate.
		LightsteamLightData data = LS_ReadLight(i, context);
		if (data.position.w == 0 && (LS_LightCount.y == 0 || uint(data.spot.w) == LS_LightCount.y))
		{
			light = LS_EvaluateLight(data, context);
			return true;
		}
	}
	light = (LightSample)0;
	return false;
}

float2 LS_PanoramaUV(float3 direction, float2 rotation, float lod, float height)
{
	// Match the skybox's world orientation. Wrap horizontally but keep the
	// vertical filter footprint inside the panorama at either pole.
	float3 d = direction;
	d.z = -d.z;
	d.xz = float2(dot(d.xz, rotation), dot(d.xz, float2(-rotation.y, rotation.x)));
	float longitude = dot(d.xz, d.xz) > 1e-10 ? atan2(d.x, d.z) : 0;
	float2 uv = float2(longitude / 6.2831853, asin(clamp(d.y, -1, 1)) / 3.14159265) + 0.5;
	float edge = min(0.5, 0.5 * exp2(ceil(lod)) / height);
	uv.y = clamp(uv.y, edge, 1 - edge);
	return uv;
}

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

)" + medium + R"(
float3 LS_EnvironmentRadiance(float3 base, float3 positionWS, float3 direction, float blur)
{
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
	[branch] if (LS_ExtendedLighting && LS_RaySettings.z > 0)
	{
		float coverage;
		float4 bounce = LS_RayLighting(context, 1, coverage);
		base = base * (1 - coverage * bounce.a) + bounce.rgb * (coverage * LS_RaySettings.z);
	}
	return base;
}

float3 GetIndirectDiffuse(LightingContext context)
{
	return GetUnoccludedIndirectDiffuse(context) * GetAmbientOcclusion(context);
}

float3 LS_DebugSurface(LightingContext context, float depth)
{
	int mode = int(LS_Occlusion.w);
	if (mode == 1) return (1 - exp(-.1 * LinearEyeDepth(depth))).xxx;
	if (mode == 2) return context.normalWS * .5 + .5;
	if (mode == 3)
	{
		float count = GetLightCount(context);
		float tile = any((GetLogicalPixel(context.pixelPosition) & 15) == 0) ? .35 : 1;
		return saturate(float3(count / 16, count / 4, .1)) * tile;
	}
	if (mode == 4)
	{
		if (LS_Shadow.x < 1) return 0;
		float2 uv = GetScreenUV(context.pixelPosition);
		float z = LS_ShadowAtlas.SampleLevel(LS_ShadowSampler, uv, 0);
		return (1 - z).xxx;
	}
	if (mode == 5) return GetAmbientOcclusion(context).xxx;
	return GetUnoccludedIndirectDiffuse(context);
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
	[branch] if (LS_RaySettings.w > 0 && roughness < .7)
	{
		float coverage;
		float4 ray = LS_RayLighting(context, 2, coverage);
		float fade = coverage * (1 - smoothstep(.18, .7, roughness));
		result = result * (1 - fade * ray.a) + ray * fade;
	}
	return result;
}

float3 SampleReflection(LightingContext context, float roughness)
{
	return LS_Reflection(context, roughness).rgb;
}

float3 LS_DirectDiffuse(LightingContext context)
{
	float3 total = 0;
	for (int i = 0; i < GetLightCount(context); i++)
	{
		LightSample light = GetLight(i, context);
		total += light.color * saturate(dot(context.normalWS, light.direction));
	}
	return total;
}

// Preserve the historical Lit and stylized response for existing game shaders.
float3 ShadeDiffuse(LightingContext context)
{
	return GetIndirectDiffuse(context) + LS_DirectDiffuse(context);
}

// Indirect maps already include the Lambert factor. Normalize only the live lights.
float3 ShadeLambert(LightingContext context)
{
	return GetIndirectDiffuse(context) + LS_DirectDiffuse(context) / 3.14159265;
}

float3 UnpackNormal(float4 value, float scale = 1)
{
	float2 xy = (value.xy * 2 - 1) * scale;
	return LS_Unit(float3(xy, sqrt(saturate(1 - dot(xy, xy)))));
}

float3 TangentToWorld(float3 normalTS, float3 normalWS, float4 tangentWS)
{
	float3 tangent = LS_Unit(tangentWS.xyz - normalWS * dot(normalWS, tangentWS.xyz));
	float3 bitangent = cross(normalWS, tangent) * tangentWS.w;
	return LS_Unit(normalTS.x * tangent + normalTS.y * bitangent + normalTS.z * normalWS);
}

float2 TransformUV(float2 uv, float4 scaleOffset, float rotation = 0)
{
	float sine, cosine;
	sincos(rotation, sine, cosine);
	return mul(float2x2(cosine, -sine, sine, cosine), uv * scaleOffset.xy) + scaleOffset.zw;
}

float RimFactor(LightingContext context, float power)
{
	return pow(saturate(1 - dot(context.normalWS, context.viewWS)), max(0.001, power));
}

float OrderedDither(int2 pixel)
{
	uint2 p = uint2(pixel) & 3u;
	uint2 pair = uint2(p.x ^ p.y, p.y);
	uint code = 8 * (pair.x & 1) + 4 * (pair.y & 1) + (pair.x & 2) + (pair.y >> 1);
	return (code + 0.5) / 16.0;
}

float SampleLightRamp(float amount, float bands)
{
	float intervals = max(round(bands) - 1, 1);
	return round(saturate(amount) * intervals) / intervals;
}

float3 SampleLightRamp(Texture2D ramp, SamplerState samplerRamp, float amount)
{
	uint width, height;
	ramp.GetDimensions(width, height);
	float u = (0.5 + saturate(amount) * (width - 1)) / width;
	return ramp.SampleLevel(samplerRamp, float2(u, 0.5), 0).rgb;
}

float3 SamplePalette(Texture2D palette, SamplerState samplerPalette, float index, float size)
{
	return palette.SampleLevel(samplerPalette, float2((clamp(floor(index), 0, size - 1) + 0.5) / size, 0.5), 0).rgb;
}

// Reorient a tangent-space detail normal around the base normal.
float3 BlendDetailNormal(float3 base, float3 detail)
{
	float3 t = base + float3(0, 0, 1);
	float3 u = detail * float3(-1, -1, 1);
	return LS_Unit(t * dot(t, u) - u * t.z);
}

// Pixel stage only. Broaden narrow GGX highlights over the pixel's normal variation.
float FilterRoughness(float roughness, float3 normalWS)
{
	float3 dx = ddx(normalWS);
	float3 dy = ddy(normalWS);
	float variance = min(0.12, 0.25 * (dot(dx, dx) + dot(dy, dy)));
	float alpha = saturate(roughness) * saturate(roughness);
	return sqrt(sqrt(saturate(alpha * alpha + variance)));
}

// The shared split-sum lookup is bound only when the shader samples it.
Texture2D<float4> LS_BRDF;
SamplerState sampler_LS_BRDF;

struct PBRSurface
{
	float3 albedo;
	float metallic;
	float roughness;
	float occlusion;
	float3 emission;
};

)" + layers + R"(
float3 ShadeBands(LightingContext context, float3 baseColor, float bands, float rim, float highlights)
{
	float3 diffuse = GetIndirectDiffuse(context);
	float3 specular = 0;
	for (int i = 0; i < GetLightCount(context); i++)
	{
		LightSample light = GetLight(i, context);
		float nl = saturate(dot(context.normalWS, light.direction));
		diffuse += light.color * SampleLightRamp(nl, bands);
		float3 h = LS_Unit(context.viewWS + light.direction);
		specular += light.color * step(0.97, dot(context.normalWS, h)) * nl;
	}
	return baseColor * (diffuse + rim * RimFactor(context, 3)) + specular * highlights;
}

float3 FlatNormal(float3 positionWS, float3 reference)
{
	float3 n = LS_Unit(cross(ddx(positionWS), ddy(positionWS)));
	return dot(n, reference) < 0 ? -n : n;
}

struct SurfaceVertex
{
	float3 position : POSITION;
	float3 normal : NORMAL;
	float2 uv : TEXCOORD0;
	float4 tangent : TANGENT;
	float4 color : COLOR0;
	float2 uv1 : TEXCOORD1;
};

struct SurfaceInput
{
	float4 position : SV_Position;
	float3 positionWS : TEXCOORD0;
	float3 normalWS : TEXCOORD1;
	float2 uv : TEXCOORD2;
	float2 uv1 : TEXCOORD3;
	float4 color : TEXCOORD4;
	float4 tangentWS : TEXCOORD5;
	float4 currentClip : TEXCOORD6;
	float4 previousClip : TEXCOORD7;
	float3 vertexLight : TEXCOORD8;
	float2 lightmapUV : TEXCOORD10;
#if LS_PASS == 5
	nointerpolation uint instanceID : TEXCOORD9;
#endif
};
#endif
)";
}
