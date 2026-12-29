#ifndef LIGHTSTEAM_LIGHTING_INCLUDED
#define LIGHTSTEAM_LIGHTING_INCLUDED

#include "ShaderLibrary/Lights.hlsl"
#include "ShaderLibrary/Shadows.hlsl"

LightingContext GetLightingContext(float3 positionWS, float3 normalWS, float2 pixelPosition)
{
	LightingContext context;
	context.positionWS = positionWS;
	context.normalWS = LS_Unit(normalWS);
	context.geometricNormalWS = context.normalWS;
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

// A simple Blinn-Phong lobe for custom styles. Use the same candidate
// list, attenuation and shadow visibility as the other light helpers.
float3 ShadeSpecular(LightingContext context, float smoothness)
{
	float power = exp2(1 + 10 * saturate(smoothness));
	float3 total = 0;
	for (int i = 0; i < GetLightCount(context); ++i)
	{
		LightSample light = GetLight(i, context);
		float facing = saturate(dot(context.normalWS, light.direction));
		float3 halfVector = LS_Unit(light.direction + context.viewWS);
		float highlight = saturate(dot(context.normalWS, halfVector));
		total += light.color * facing * pow(highlight, power);
	}
	return total;
}

LightSample GetMainLight(LightingContext context)
{
	LightSample light;
	TryGetMainLight(context, light);
	return light;
}

bool IsDirectionalLight(LightSample light)
{
	return light.type == 0;
}

bool IsAreaLight(LightSample light)
{
	return light.type == 3;
}

float3 GetUnshadowedLightColor(LightSample light)
{
	return light.sourceColor * (light.distanceAttenuation * light.coneAttenuation);
}

float3 GetDirectDiffuse(LightingContext context)
{
	return LS_DirectDiffuse(context) / 3.14159265;
}

#endif
