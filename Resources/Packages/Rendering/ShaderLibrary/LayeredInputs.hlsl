#ifndef LIGHTSTEAM_LAYERED_INPUTS_INCLUDED
#define LIGHTSTEAM_LAYERED_INPUTS_INCLUDED

#include "ShaderLibrary/StandardInputs.hlsl"

float transmission, thickness, attenuationDistance, ior;
float coat, coatRoughness, coatNormalScale, useCoatNormal;
float anisotropy, anisotropyRotation, useAnisotropyMap;
float sheen, sheenRoughness, thicknessMapGreen, thicknessInModelUnits;
float4 attenuationColor, sheenColor;
float4 coatMapTransform;
float coatMapRotation, coatMapUV;
Texture2D coatMap;
SamplerState sampler_coatMap;
float4 coatRoughnessMapTransform;
float coatRoughnessMapRotation, coatRoughnessMapUV;
Texture2D coatRoughnessMap;
SamplerState sampler_coatRoughnessMap;
float4 coatNormalMapTransform;
float coatNormalMapRotation, coatNormalMapUV;
Texture2D coatNormalMap;
SamplerState sampler_coatNormalMap;
float4 sheenColorMapTransform;
float sheenColorMapRotation, sheenColorMapUV;
Texture2D sheenColorMap;
SamplerState sampler_sheenColorMap;
float4 sheenRoughnessMapTransform;
float sheenRoughnessMapRotation, sheenRoughnessMapUV;
Texture2D sheenRoughnessMap;
SamplerState sampler_sheenRoughnessMap;
float4 anisotropyMapTransform;
float anisotropyMapRotation, anisotropyMapUV;
Texture2D anisotropyMap;
SamplerState sampler_anisotropyMap;
#ifdef LS_TRANSMISSION_MAP
float4 transmissionMapTransform;
float transmissionMapRotation, transmissionMapUV;
Texture2D transmissionMap;
SamplerState sampler_transmissionMap;
#endif
float4 thicknessMapTransform;
float thicknessMapRotation, thicknessMapUV;
Texture2D thicknessMap;
SamplerState sampler_thicknessMap;

PBRLayers ReadVolume(SurfaceInput input, float scattering)
{
	PBRLayers layers = DefaultPBRLayers(input.tangentWS);
	[branch] if (coat > 0)
	{
		float2 uv = Coordinates(input, coatMapUV, coatMapTransform, coatMapRotation);
		layers.coat = coat * coatMap.Sample(sampler_coatMap, uv).r;
		uv = Coordinates(input, coatRoughnessMapUV, coatRoughnessMapTransform, coatRoughnessMapRotation);
		layers.coatRoughness = coatRoughness * coatRoughnessMap.Sample(sampler_coatRoughnessMap, uv).g;
		[branch] if (useCoatNormal > .5)
		{
			uv = Coordinates(input, coatNormalMapUV, coatNormalMapTransform, coatNormalMapRotation);
			float3 n = UnpackNormal(coatNormalMap.Sample(sampler_coatNormalMap, uv), coatNormalScale);
			layers.coatNormalWS = TangentToWorld(n, LS_Unit(input.normalWS), input.tangentWS);
			layers.coatRoughness = FilterRoughness(layers.coatRoughness, layers.coatNormalWS);
		}
	}
	layers.anisotropy = anisotropy;
	layers.anisotropyRotation = anisotropyRotation;
	[branch] if (useAnisotropyMap > .5 && anisotropy != 0)
	{
		float2 uv = Coordinates(input, anisotropyMapUV, anisotropyMapTransform, anisotropyMapRotation);
		float3 grain = anisotropyMap.Sample(sampler_anisotropyMap, uv).rgb;
		float2 direction = grain.xy * 2 - 1;
		layers.anisotropy *= grain.b;
		if (dot(direction, direction) > 1e-6) layers.anisotropyRotation += atan2(direction.y, direction.x);
	}
	[branch] if (sheen > 0)
	{
		float2 uv = Coordinates(input, sheenColorMapUV, sheenColorMapTransform, sheenColorMapRotation);
		layers.sheen = sheen;
		layers.sheenColor = sheenColor.rgb * sheenColorMap.Sample(sampler_sheenColorMap, uv).rgb;
		uv = Coordinates(input, sheenRoughnessMapUV, sheenRoughnessMapTransform, sheenRoughnessMapRotation);
		layers.sheenRoughness = sheenRoughness * sheenRoughnessMap.Sample(sampler_sheenRoughnessMap, uv).a;
	}
	layers.ior = ior;
	layers.transmission = transmission;
#ifdef LS_TRANSMISSION_MAP
	[branch] if (transmission > 0)
	{
		float2 uv = Coordinates(input, transmissionMapUV, transmissionMapTransform, transmissionMapRotation);
		layers.transmission = transmission * transmissionMap.Sample(sampler_transmissionMap, uv).r;
	}
#endif
	layers.thickness = 0;
	[branch] if (thickness > 0 && (transmission > 0 || scattering > 0))
	{
		float2 uv = Coordinates(input, thicknessMapUV, thicknessMapTransform, thicknessMapRotation);
		float2 channels = thicknessMap.Sample(sampler_thicknessMap, uv).rg;
		layers.thickness = thickness * (thicknessMapGreen > .5 ? channels.g : channels.r);
		if (thicknessInModelUnits > .5)
		{
			float3 normal = mul((float3x3)LS_WorldToObject, LS_Unit(input.normalWS));
			layers.thickness /= max(length(normal), 1e-5);
		}
	}
	layers.attenuationColor = attenuationColor.rgb;
	layers.attenuationDistance = attenuationDistance;
	return layers;
}

#endif
