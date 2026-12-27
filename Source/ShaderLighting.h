#pragma once
#include <string>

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
[[vk::binding(2, 0)]] Texture2D<float> LS_ShadowAtlas;
[[vk::binding(3, 0)]] SamplerState LS_ShadowSampler;
[[vk::binding(4, 0)]] Texture2D<float4> LS_Environment;
[[vk::binding(5, 0)]] SamplerState LS_EnvironmentSampler;
[[vk::binding(6, 0)]] Texture2D<float4> LS_PrimaryProbe;
[[vk::binding(7, 0)]] Texture2D<float4> LS_SecondaryProbe;

struct LightingContext
{
	float3 positionWS;
	float3 normalWS;
	float3 viewWS;
	float2 pixelPosition;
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

float4 CaptureMask(float3 normalWS, float alpha)
{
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

float3 ReconstructWorldPosition(float2 uv, float depth)
{
	float z = -LinearEyeDepth(depth);
	float2 xy = ((uv * 2 - 1) * (z * LS_MATRIX_P[3][2] + LS_MATRIX_P[3][3]) -
		float2(LS_MATRIX_P[0][3], LS_MATRIX_P[1][3])) / float2(LS_MATRIX_P[0][0], LS_MATRIX_P[1][1]);
	return _WorldSpaceCameraPos + mul(float3(xy, z), (float3x3)LS_MATRIX_V);
}

LightingContext GetLightingContext(float3 positionWS, float3 normalWS, float2 pixelPosition)
{
	LightingContext context;
	context.positionWS = positionWS;
	context.normalWS = LS_Unit(normalWS);
	context.viewWS = GetViewDirectionWS(positionWS);
	context.pixelPosition = pixelPosition;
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
	float total = 0;
	int radius = int(LS_ShadowControl[tile].x);
	for (int y = -radius; y <= radius; y++)
	{
		for (int x = -radius; x <= radius; x++)
		{
			float2 pos = clamp(uv + float2(x, y) * stepSize, rect.xy + stepSize * .5, limit);
			float depth = LS_ShadowAtlas.SampleLevel(LS_ShadowSampler, pos, 0);
			total += step(reference, depth);
		}
	}
	float width = 2 * radius + 1;
	return lerp(1, total / (width * width), saturate(LS_ShadowSettings[tile].z));
}

float GetShadowVisibility(LightingContext context, uint id)
{
#if LS_PASS == 1
	return 1;
#else
	if (LS_Shadow.x < 0.5 || LS_ObjectSettings.w > 0) return 1;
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
		if (split <= 0 || eyeDepth <= split * .9) return visibility;
		blend = saturate((eyeDepth / split - .9) * 10);
		if (tile + 1 >= int(LS_Shadow.x) || LS_ShadowSettings[min(tile + 1, 15)].x != settings.x)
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
	result.sourceColor = data.color.rgb;
	result.distanceAttenuation = 1;
	result.coneAttenuation = 1;
	result.shadowVisibility = GetShadowVisibility(context, result.id);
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

float3 GetIndirectDiffuse(LightingContext context)
{
	float intensity = LS_EnvironmentSettings.z;
	if (intensity <= 0) return GetAmbientLight();
	uint width, height, levels;
	LS_Environment.GetDimensions(0, width, height, levels);
	// Environment imports store cosine-weighted irradiance just after
	// the last roughness level. Ordinary panoramas use the equivalent broad mip.
	float lod = min(levels - 1.0, max(1.0, levels - 5.0));
	float2 uv = LS_PanoramaUV(context.normalWS, LS_EnvironmentSettings.xy, lod, height);
	return LS_Environment.SampleLevel(LS_EnvironmentSampler, uv, lod).rgb * intensity;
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
float4 LS_LocalReflection(Texture2D<float4> image, int index, float3 position, float3 direction, float roughness)
{
	float4 center = LS_ProbeCenter[index];
	float4 box = LS_ProbeExtents[index];
	float3 offset = position - center.xyz;
	float3 margin = box.xyz - abs(offset);
	float distance = min(margin.x, min(margin.y, margin.z));
	if (distance <= 0 || center.w <= 0) return 0;
	float fade = box.w > 0 ? saturate(distance / box.w) : 1;
	float3 signs = lerp(-1.0.xxx, 1.0.xxx, step(0, direction));
	float3 exitTime = (box.xyz - offset * signs) / max(abs(direction), 1e-8);
	float3 hit = offset + direction * min(exitTime.x, min(exitTime.y, exitTime.z));
	float3 color = LS_SpecularMap(image, LS_Unit(hit), float2(1, 0), roughness) * center.w;
	return float4(color * fade, fade);
}

float4 LS_Reflection(LightingContext context, float roughness)
{
	float3 direction = reflect(-context.viewWS, context.normalWS);
	float4 result = 0;
	if (LS_ProbeCenter[0].w > 0)
		result = LS_LocalReflection(LS_PrimaryProbe, 0, context.positionWS, direction, roughness);
	if (result.a < 1 && LS_ProbeCenter[1].w > 0)
		result += (1 - result.a) * LS_LocalReflection(LS_SecondaryProbe, 1, context.positionWS, direction, roughness);
	if (result.a < 1 && LS_EnvironmentSettings.w > 0)
	{
		float3 sky = LS_SpecularMap(LS_Environment, direction, LS_EnvironmentSettings.xy, roughness);
		result.rgb += (1 - result.a) * sky * LS_EnvironmentSettings.w;
		result.a = 1;
	}
	return result;
}

float3 SampleReflection(LightingContext context, float roughness)
{
	return LS_Reflection(context, roughness).rgb;
}

float3 ShadeDiffuse(LightingContext context)
{
	float3 total = GetIndirectDiffuse(context);
	for (int i = 0; i < GetLightCount(context); i++)
	{
		LightSample light = GetLight(i, context);
		total += light.color * saturate(dot(context.normalWS, light.direction));
	}
	return total;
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
	return ramp.SampleLevel(samplerRamp, float2(saturate(amount), 0.5), 0).rgb;
}

float3 SamplePalette(Texture2D palette, SamplerState samplerPalette, float index, float size)
{
	return palette.SampleLevel(samplerPalette, float2((clamp(floor(index), 0, size - 1) + 0.5) / size, 0.5), 0).rgb;
}

struct PBRSurface
{
	float3 albedo;
	float metallic;
	float roughness;
	float occlusion;
	float3 emission;
};

float3 ShadePBR(LightingContext context, PBRSurface surface)
{
	const float pi = 3.14159265;
	float3 n = context.normalWS;
	float3 v = context.viewWS;
	float nv = max(saturate(dot(n, v)), 1e-4);
	float metallic = saturate(surface.metallic);
	float roughness = clamp(surface.roughness, 0.045, 1);
	float alpha = roughness * roughness;
	float a2 = alpha * alpha;
	float3 f0 = lerp(0.04, surface.albedo, metallic);
	float3 diffuse = surface.albedo * (1 - metallic);
	float3 indirect = GetIndirectDiffuse(context) * diffuse;
	if (LS_EnvironmentSettings.w > 0 || LS_ProbeCenter[0].w > 0 || LS_ProbeCenter[1].w > 0)
	{
		float3 fresnel = f0 + (max(1 - roughness, f0) - f0) * pow(1 - nv, 5);
		float4 reflection = LS_Reflection(context, roughness);
		indirect = (1 - fresnel * reflection.a) * indirect + fresnel * reflection.rgb;
	}
	float3 total = indirect * surface.occlusion;
	for (int i = 0; i < GetLightCount(context); i++)
	{
		LightSample light = GetLight(i, context);
		float nl = saturate(dot(n, light.direction));
		if (nl <= 0)
		{
			continue;
		}
		float3 h = LS_Unit(v + light.direction);
		float nh = saturate(dot(n, h));
		float vh = saturate(dot(v, h));
		float denominator = nh * nh * (a2 - 1) + 1;
		float distribution = a2 / max(pi * denominator * denominator, 1e-12);
		float viewMask = nl * sqrt(nv * nv * (1 - a2) + a2);
		float lightMask = nv * sqrt(nl * nl * (1 - a2) + a2);
		float visibility = 0.5 / max(viewMask + lightMask, 1e-6);
		float3 fresnel = f0 + (1 - f0) * pow(1 - vh, 5);
		float3 specular = distribution * visibility * fresnel;
		total += ((1 - fresnel) * diffuse / pi + specular) * light.color * nl;
	}
	return total + surface.emission;
}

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
#if LS_PASS == 5
	nointerpolation uint instanceID : TEXCOORD9;
#endif
};
#endif
)";
}
