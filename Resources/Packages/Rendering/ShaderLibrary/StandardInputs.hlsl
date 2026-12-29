#ifndef LIGHTSTEAM_STANDARD_INPUTS_INCLUDED
#define LIGHTSTEAM_STANDARD_INPUTS_INCLUDED

#include "ShaderLibrary/Layers.hlsl"

float4 color, emission, uvTransform;
float4 normalMapTransform, metallicRoughnessTransform, occlusionMapTransform, emissionMapTransform;
float normalMapRotation, metallicRoughnessRotation, occlusionMapRotation, emissionMapRotation;
float metallic, roughness, normalScale, occlusionStrength, cutoff, uvRotation;
float albedoUV, metallicRoughnessUV, normalMapUV, occlusionMapUV, emissionMapUV;
float4 detailColorTransform, detailNormalTransform;
float useDetailColor, useDetailNormal, useDetailMask, detailNormalScale;
Texture2D detailColor, detailNormal;
SamplerState sampler_detailColor, sampler_detailNormal;
Texture2D albedo, metallicRoughness, normalMap, occlusionMap, emissionMap;
SamplerState sampler_albedo, sampler_metallicRoughness, sampler_normalMap, sampler_occlusionMap, sampler_emissionMap;

float2 Coordinates(SurfaceInput input, float useUV1, float4 transform, float rotation)
{
	return TransformUV(useUV1 > 0.5 ? input.uv1 : input.uv, transform, rotation);
}

float4 ReadAlbedo(SurfaceInput input)
{
	float2 albedoCoord = Coordinates(input, albedoUV, uvTransform, uvRotation);
	return albedo.Sample(sampler_albedo, albedoCoord) * GetInstanceColor(color) * input.color;
}

PBRSurface ReadSurface(SurfaceInput input, inout LightingContext context, float3 relief, float4 base)
{
	float2 materialCoord = Coordinates(input, metallicRoughnessUV, metallicRoughnessTransform, metallicRoughnessRotation);
	float2 normalCoord = Coordinates(input, normalMapUV, normalMapTransform, normalMapRotation);
	float2 aoCoord = Coordinates(input, occlusionMapUV, occlusionMapTransform, occlusionMapRotation);
	float2 emissionCoord = Coordinates(input, emissionMapUV, emissionMapTransform, emissionMapRotation);
	float2 factors = metallicRoughness.Sample(sampler_metallicRoughness, materialCoord).bg;
	float3 normalTS = UnpackNormal(normalMap.Sample(sampler_normalMap, normalCoord), normalScale);
	if (relief.z < 1) normalTS = BlendDetailNormal(relief, normalTS);
	[branch] if (useDetailColor > 0.5 || useDetailNormal > 0.5)
	{
		float mask = 1;
		[branch] if (useDetailColor > 0.5 || useDetailMask > 0.5)
		{
			float2 uv = TransformUV(input.uv, detailColorTransform);
			float4 detail = detailColor.Sample(sampler_detailColor, uv);
			if (useDetailMask > 0.5) mask = detail.a;
			// Mid-grey in the sRGB source leaves the base unchanged.
			if (useDetailColor > 0.5) base.rgb *= lerp(1.0.xxx, detail.rgb / 0.21586, mask);
		}
		[branch] if (useDetailNormal > 0.5)
		{
			float2 uv = TransformUV(input.uv, detailNormalTransform);
			float3 detail = UnpackNormal(detailNormal.Sample(sampler_detailNormal, uv), detailNormalScale * mask);
			normalTS = BlendDetailNormal(normalTS, detail);
		}
	}
	context.normalWS = TangentToWorld(normalTS, context.normalWS, input.tangentWS);
	float occlusion = occlusionMap.Sample(sampler_occlusionMap, aoCoord).r;
	PBRSurface surface;
	surface.albedo = base.rgb;
	surface.metallic = metallic * factors.x;
	surface.roughness = FilterRoughness(roughness * factors.y, context.normalWS);
	surface.occlusion = lerp(1, occlusion, occlusionStrength);
	surface.emission = emission.rgb * emissionMap.Sample(sampler_emissionMap, emissionCoord).rgb;
	return surface;
}

#endif
