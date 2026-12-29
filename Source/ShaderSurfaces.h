#pragma once
#include <string>

namespace InEngineShaders
{
	// All generated passes call the same surface and deformation functions. DXC removes
	// unused work when only coverage, normals or motion survive the fragment stage.
	inline const std::string surfaceStages = R"(
#if LS_PASS == 5
SurfaceInput LS_Vertex(SurfaceVertex vertex, uint instanceID : SV_InstanceID, uint vertexID : SV_VertexID)
#elif LS_PASS == 2
SurfaceInput LS_Vertex(SurfaceVertex vertex, float3 previousPosition : PREVIOUSPOSITION, uint vertexID : SV_VertexID)
#else
SurfaceInput LS_Vertex(SurfaceVertex vertex, uint vertexID : SV_VertexID)
#endif
{
	SurfaceInput result = (SurfaceInput)0;
#if LS_PASS == 5
	LS_Instance = instanceID;
	result.instanceID = instanceID;
#endif
	SurfaceVertex previous = vertex;
#if LS_PASS == 2
	previous.position = previousPosition;
#endif
	result.lightmapUV = GetLightmapUV(vertex.uv, vertex.uv1, vertexID);
#ifdef LS_DEFORM
	LS_DEFORM(vertex, _Time.y);
	LS_DEFORM(previous, LS_ObjectSettings.z);
#endif
	result.positionWS = ObjectToWorldPos(vertex.position);
	result.position = WorldToClipPos(result.positionWS);
	result.currentClip = result.position;
	result.previousClip = mul(LS_PreviousMVP, float4(previous.position, 1));
	result.normalWS = LS_Unit(mul(vertex.normal, (float3x3)LS_WorldToObject));
	float handedness = determinant((float3x3)LS_ObjectToWorld) < 0 ? -1 : 1;
	result.tangentWS = float4(mul((float3x3)LS_ObjectToWorld, vertex.tangent.xyz), vertex.tangent.w * handedness);
	result.uv = vertex.uv;
	result.uv1 = vertex.uv1;
	result.color = vertex.color;
#ifdef LS_VERTEX_LIGHTING
	result.vertexLight = ShadeDiffuse(result.positionWS, result.normalWS);
#endif
	return result;
}

// Blockers share a threshold at a logical pixel regardless of their draw order
// or distance. Sun views and static probes have no reveal targets.
void LS_RevealWall(float4 position)
{
	if (LS_ObjectSettings.y >= 0 || LS_RevealControl.x < 1) return;
	int2 pixel = (GetLogicalPixel(position.xy) + int2(LS_RevealControl.zw)) & 3;
	static const uint threshold[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
	if (threshold[pixel.y * 4 + pixel.x] + 0.5 >= LS_RevealControl.y * 16) return;
	for (int i = 0; i < int(LS_RevealControl.x); ++i)
	{
		float4 target = LS_Reveal[i];
		float2 delta = position.xy - LS_Raster.xy - target.xy;
		if (position.z < target.z && dot(delta, delta) <= target.w) discard;
	}
}

#if LS_PASS == 1
void LS_Fragment(SurfaceInput input, bool front : SV_IsFrontFace)
#else
float4 LS_Fragment(SurfaceInput input, bool front : SV_IsFrontFace) : SV_Target
#endif
{
#if LS_PASS == 5
	LS_Instance = input.instanceID;
#endif
	if (!front)
	{
		input.normalWS = -input.normalWS;
	}
	LightingContext context = GetLightingContext(input.positionWS, input.normalWS, input.position.xy);
	context.lightmapUV = input.lightmapUV;
	float4 surface = LS_SURFACE(input, context);
	LS_RevealWall(input.position);
#if LS_PASS == 1
	// Fragment coverage comes from the surface. The rasterizer writes depth.
	return;
#elif LS_PASS == 2
	if (input.previousClip.w <= 1e-6 || input.currentClip.w <= 1e-6) return 0;
	float3 previous = input.previousClip.xyz / input.previousClip.w;
	float2 motion = 0.5 * (input.currentClip.xy / input.currentClip.w - previous.xy);
	if (previous.z < 0 || previous.z > 1 || any(abs(motion) >= 1)) return 0;
	// Validity distinguishes transparent motion from opaque geometry and
	// preserves the zero marker for newly visible or invalid surfaces.
	return float4(motion, 1 - previous.z, LS_ObjectSettings.w < 0 ? .5 : 1);
#elif LS_PASS == 3
	return SelectionMask(input.position.z);
#elif LS_PASS == 4
	return CaptureMask(context.normalWS, surface.a);
#else
#if LS_PASS == 5
	// Billboards use zero identity and carry their soft edge distance in z.
	if (LS_ObjectSettings.y == 0 && LS_ObjectSettings.z > 0)
		surface.a *= SoftIntersection(input.position, LS_ObjectSettings.z);
#endif
	if (LS_Occlusion.w > 0) surface.rgb = LS_DebugSurface(context, input.position.z);
#ifndef LS_CUSTOM_FOG
	else surface.rgb = ApplySurfaceFog(surface.rgb, context, surface.a);
#endif
	// Multiplicative blends store a factor. Other forward surfaces store radiance.
	if (LS_FogBlend != 5) surface.rgb = LS_EncodeRadiance(surface.rgb);
	return surface;
#endif
}
)";

	inline const std::string pbrProperties = R"hlsl(
	Properties
	{
		color ("Color", Color) = (1, 1, 1, 1)
		albedo ("Albedo", 2D) = "white"
		metallic ("Metallic", Range(0, 1)) = 0
)hlsl";

	inline const std::string pbrRoughness = R"hlsl(		roughness ("Roughness", Range(0, 1)) = 0.5
)hlsl";

	inline const std::string pbrMaps = R"hlsl(
		metallicRoughness ("Metallic (B), roughness (G)", 2D) = "white"
		normalMap ("Normal map", 2D) = "bump"
		normalScale ("Normal strength", Float) = 1
		occlusionMap ("Occlusion (R)", 2D) = "white"
		occlusionStrength ("Occlusion strength", Range(0, 1)) = 1
		emission ("Emission", Color) = (0, 0, 0, 1)
		emissionMap ("Emission map", 2D) = "white"
		[Toggle] useDetailMask ("Mask detail with detail color alpha", Float) = 0
		[Toggle] useDetailColor ("Enable detail color", Float) = 0
		detailColor ("Detail color", 2D) = "gray"
		detailColorTransform ("Detail color scale and offset", Vector) = (4, 4, 0, 0)
		[Toggle] useDetailNormal ("Enable detail normal", Float) = 0
		detailNormal ("Detail normal", 2D) = "bump"
		detailNormalTransform ("Detail normal scale and offset", Vector) = (4, 4, 0, 0)
		detailNormalScale ("Detail normal strength", Float) = 1
		cutoff ("Alpha cutoff", Range(0, 1)) = 0
		uvTransform ("Albedo UV scale and offset", Vector) = (1, 1, 0, 0)
		uvRotation ("Albedo rotation (radians)", Float) = 0
		normalMapTransform ("Normal UV scale and offset", Vector) = (1, 1, 0, 0)
		normalMapRotation ("Normal rotation (radians)", Float) = 0
		metallicRoughnessTransform ("Metallic UV scale and offset", Vector) = (1, 1, 0, 0)
		metallicRoughnessRotation ("Metallic rotation (radians)", Float) = 0
		occlusionMapTransform ("Occlusion UV scale and offset", Vector) = (1, 1, 0, 0)
		occlusionMapRotation ("Occlusion rotation (radians)", Float) = 0
		emissionMapTransform ("Emission UV scale and offset", Vector) = (1, 1, 0, 0)
		emissionMapRotation ("Emission rotation (radians)", Float) = 0
		[Toggle] albedoUV ("Albedo uses UV1", Float) = 0
		[Toggle] metallicRoughnessUV ("Metallic and roughness use UV1", Float) = 0
		[Toggle] normalMapUV ("Normal uses UV1", Float) = 0
		[Toggle] occlusionMapUV ("Occlusion uses UV1", Float) = 0
		[Toggle] emissionMapUV ("Emission uses UV1", Float) = 0
)hlsl";

	inline const std::string pbrSurface = R"hlsl(
	#pragma surface Shade
	#include "Lightsteam.hlsl"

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
		return albedo.Sample(sampler_albedo, albedoCoord) * LS_InstanceColor(color) * input.color;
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
)hlsl";

	inline const std::string pbr = "Shader \"Lightsteam/PBR\"\n{" + pbrProperties + pbrRoughness + pbrMaps +
		"\t}\n\n\tHLSLPROGRAM\n" + pbrSurface + R"hlsl(
	float4 Shade(SurfaceInput input, inout LightingContext context)
	{
		float4 base = ReadAlbedo(input);
		clip(base.a - cutoff);
		PBRSurface surface = ReadSurface(input, context, float3(0, 0, 1), base);
		return float4(ShadePBR(context, surface), base.a);
	}
	ENDHLSL
}
)hlsl";

	// Glass and Layered PBR share the same stack. Keep the eight extra maps
	// out of ordinary PBR, which also leaves its import defaults untouched.
	inline const std::string volumeProperties = R"hlsl(		coat ("Clear coat", Range(0, 1)) = 0
		coatRoughness ("Coat roughness", Range(0, 1)) = 0.12
		coatNormalScale ("Coat normal scale", Float) = 1
		[Toggle] useCoatNormal ("Separate coat normal", Float) = 0
		anisotropy ("Anisotropy", Range(-1, 1)) = 0
		anisotropyRotation ("Grain rotation (radians)", Float) = 0
		[Toggle] useAnisotropyMap ("Use direction map", Float) = 0
		sheen ("Fabric sheen", Range(0, 1)) = 0
		sheenColor ("Sheen color", Color) = (1, 1, 1, 1)
		sheenRoughness ("Sheen roughness", Range(0, 1)) = 0.5
		thickness ("Thickness", Float) = 0.1
		[Toggle] thicknessMapGreen ("Read thickness from green", Float) = 0
		[Toggle] thicknessInModelUnits ("Thickness in model units", Float) = 0
		attenuationColor ("Color at attenuation distance", Color) = (1, 1, 1, 1)
		attenuationDistance ("Attenuation distance (world units)", Float) = 1
		ior ("Index of refraction", Range(1, 2.5)) = 1.5
		coatMap ("Coat (R)", 2D) = "white"
		coatMapTransform ("Coat UV scale and offset", Vector) = (1, 1, 0, 0)
		coatMapRotation ("Coat UV rotation (radians)", Float) = 0
		[Toggle] coatMapUV ("Coat uses UV1", Float) = 0
		coatRoughnessMap ("Coat roughness (G)", 2D) = "white"
		coatRoughnessMapTransform ("Coat roughness UV scale and offset", Vector) = (1, 1, 0, 0)
		coatRoughnessMapRotation ("Coat roughness UV rotation (radians)", Float) = 0
		[Toggle] coatRoughnessMapUV ("Coat roughness uses UV1", Float) = 0
		coatNormalMap ("Coat normal (XYZ)", 2D) = "bump"
		coatNormalMapTransform ("Coat normal UV scale and offset", Vector) = (1, 1, 0, 0)
		coatNormalMapRotation ("Coat normal UV rotation (radians)", Float) = 0
		[Toggle] coatNormalMapUV ("Coat normal uses UV1", Float) = 0
		sheenColorMap ("Sheen color (sRGB)", 2D) = "white"
		sheenColorMapTransform ("Sheen color UV scale and offset", Vector) = (1, 1, 0, 0)
		sheenColorMapRotation ("Sheen color UV rotation (radians)", Float) = 0
		[Toggle] sheenColorMapUV ("Sheen color uses UV1", Float) = 0
		sheenRoughnessMap ("Sheen roughness (A)", 2D) = "white"
		sheenRoughnessMapTransform ("Sheen roughness UV scale and offset", Vector) = (1, 1, 0, 0)
		sheenRoughnessMapRotation ("Sheen roughness UV rotation (radians)", Float) = 0
		[Toggle] sheenRoughnessMapUV ("Sheen roughness uses UV1", Float) = 0
		anisotropyMap ("Anisotropy (RG direction and B strength)", 2D) = "white"
		anisotropyMapTransform ("Anisotropy UV scale and offset", Vector) = (1, 1, 0, 0)
		anisotropyMapRotation ("Anisotropy UV rotation (radians)", Float) = 0
		[Toggle] anisotropyMapUV ("Anisotropy uses UV1", Float) = 0
		thicknessMap ("Thickness (R or G)", 2D) = "white"
		thicknessMapTransform ("Thickness UV scale and offset", Vector) = (1, 1, 0, 0)
		thicknessMapRotation ("Thickness UV rotation (radians)", Float) = 0
		[Toggle] thicknessMapUV ("Thickness uses UV1", Float) = 0
)hlsl";

	inline const std::string volumeSurface = R"hlsl(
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
)hlsl";

	inline const std::string layeredPbr = "Shader \"Lightsteam/Layered PBR\"\n{" + pbrProperties + pbrRoughness +
		pbrMaps + R"hlsl(		heightMap ("Height (R)", 2D) = "white"
		heightScale ("Parallax depth (UV units)", Range(0, 0.15)) = 0
		heightNormal ("Height normal strength", Range(0, 2)) = 0
		subsurface ("Subsurface scattering", Range(0, 1)) = 0
		scatterRadius ("Scatter radius (world units)", Range(0, 0.1)) = 0.015
		scatterColor ("Scattering profile", Color) = (1, 0.63, 0.46, 1)
		transmission ("Diffuse transmission", Range(0, 1)) = 0
)hlsl" + volumeProperties + "\t}\n\n\tHLSLPROGRAM\n\t#define LS_CUSTOM_FOG\n" + pbrSurface + volumeSurface + R"hlsl(
	float heightScale, heightNormal, subsurface, scatterRadius;
	float4 scatterColor;
	Texture2D heightMap;
	SamplerState sampler_heightMap;

	float4 Shade(SurfaceInput input, inout LightingContext context)
	{
		// Keep the silhouette identical for the eye, shadow light, motion and ID.
		// Only the shading coordinates slide over the underlying mesh.
		float4 base = ReadAlbedo(input);
		clip(base.a - cutoff);
		// The diffusion-only replay already has the lit, fogged center sample.
		// Reuse it instead of evaluating the entire Forward+ material twice.
		[branch] if (LS_SceneInputs.w > 0 && LS_Detail.w == 0 && HasSceneColor() && HasSceneDepth())
		{
			PBRLayers profile = (PBRLayers)0;
			profile.subsurface = subsurface;
			profile.scatterRadius = scatterRadius;
			profile.scatterColor = scatterColor.rgb;
			float3 local = SampleSceneColor(GetScreenUV(context.pixelPosition)).rgb;
			return float4(LS_DiffuseProfile(context, local, profile), base.a);
		}
		[branch] if (heightScale > 0)
		{
			input.uv = ParallaxUV(heightMap, sampler_heightMap, input.uv, heightScale, context, input.tangentWS);
			if (albedoUV <= 0.5) base.rgb = ReadAlbedo(input).rgb;
		}
		float3 relief = float3(0, 0, 1);
		[branch] if (heightNormal > 0)
		{
			relief = HeightNormal(heightMap, sampler_heightMap, input.uv, heightNormal * 0.05);
		}
		PBRSurface surface = ReadSurface(input, context, relief, base);
		PBRLayers layers = ReadVolume(input, subsurface);
		layers.subsurface = subsurface;
		layers.scatterRadius = scatterRadius;
		layers.scatterColor = scatterColor.rgb;
		float3 color = ShadeLayeredPBR(context, surface, layers);
		return float4(ApplySurfaceFog(color, context, base.a), base.a);
	}
	ENDHLSL
}
)hlsl";

	inline const std::string glass = "Shader \"Lightsteam/Glass\"\n{" + pbrProperties +
		R"hlsl(		roughness ("Roughness", Range(0, 1)) = 0.08
)hlsl" + pbrMaps + R"hlsl(		transmission ("Transmission", Range(0, 1)) = 1
		transmissionMap ("Transmission (R)", 2D) = "white"
		transmissionMapTransform ("Transmission UV scale and offset", Vector) = (1, 1, 0, 0)
		transmissionMapRotation ("Transmission UV rotation (radians)", Float) = 0
		[Toggle] transmissionMapUV ("Transmission uses UV1", Float) = 0
		[Toggle] blendCoverage ("Blend albedo alpha after cutoff", Float) = 1
)hlsl" + volumeProperties + R"hlsl(	}

	Blend SrcAlpha OneMinusSrcAlpha
	ZWrite Off
	HLSLPROGRAM
	#define LS_CUSTOM_FOG
	#define LS_TRANSMISSION_MAP
	float blendCoverage;
)hlsl" + pbrSurface + volumeSurface + R"hlsl(
	float4 Shade(SurfaceInput input, inout LightingContext context)
	{
		float4 base = ReadAlbedo(input);
		clip(base.a - cutoff);
		// OPAQUE and surviving MASK fragments cover the entire pixel even on clear glass.
		float coverage = blendCoverage > 0.5 ? base.a : 1;
		PBRSurface surface = ReadSurface(input, context, float3(0, 0, 1), base);
		return ShadeGlass(context, surface, ReadVolume(input, 0), input.position.z, coverage);
	}
	ENDHLSL
}
)hlsl";

	inline const std::string cel = R"(Shader "Lightsteam/Cel"
{
	Properties
	{
		color ("Color", Color) = (1, 1, 1, 1)
		albedo ("Albedo", 2D) = "white"
		bands ("Bands", Range(2, 12)) = 4
		rim ("Rim", Range(0, 1)) = 0.15
		highlight ("Highlight", Range(0, 1)) = 0.25
		cutoff ("Alpha cutoff", Range(0, 1)) = 0
	}

	HLSLPROGRAM
	#pragma surface Shade
	#include "Lightsteam.hlsl"
	float4 color;
	float bands, rim, highlight, cutoff;
	Texture2D albedo;
	SamplerState sampler_albedo;
	float4 Shade(SurfaceInput input, LightingContext context)
	{
		float4 base = albedo.Sample(sampler_albedo, input.uv) * LS_InstanceColor(color) * input.color;
		clip(base.a - cutoff);
		return float4(ShadeBands(context, base.rgb, bands, rim, highlight), base.a);
	}
	ENDHLSL
}
)";

	inline const std::string flat = R"(Shader "Lightsteam/Flat"
{
	Properties
	{
		color ("Color", Color) = (1, 1, 1, 1)
		albedo ("Albedo", 2D) = "white"
	}
	HLSLPROGRAM
	#pragma surface Shade
	#include "Lightsteam.hlsl"
	float4 color;
	Texture2D albedo;
	SamplerState sampler_albedo;
	float4 Shade(SurfaceInput input, inout LightingContext context)
	{
		float4 base = LS_InstanceColor(color) * input.color * albedo.Sample(sampler_albedo, input.uv);
		context.normalWS = FlatNormal(input.positionWS, context.normalWS);
		return float4(base.rgb * ShadeDiffuse(context), base.a);
	}
	ENDHLSL
}
)";

	inline const std::string vertexLit = R"(Shader "Lightsteam/VertexLit"
{
	Properties
	{
		color ("Color", Color) = (1, 1, 1, 1)
		albedo ("Albedo", 2D) = "white"
	}
	HLSLPROGRAM
	#pragma surface Shade
	#define LS_VERTEX_LIGHTING
	#include "Lightsteam.hlsl"
	float4 color;
	Texture2D albedo;
	SamplerState sampler_albedo;
	float4 Shade(SurfaceInput input, LightingContext context)
	{
		float4 base = LS_InstanceColor(color) * input.color * albedo.Sample(sampler_albedo, input.uv);
		return float4(base.rgb * input.vertexLight, base.a);
	}
	ENDHLSL
}
)";

	inline const std::string matCap = R"(Shader "Lightsteam/MatCap"
{
	Properties
	{
		color ("Color", Color) = (1, 1, 1, 1)
		albedo ("Albedo", 2D) = "white"
		matcap ("Material capture", 2D) = "white"
	}
	HLSLPROGRAM
	#pragma surface Shade
	#include "Lightsteam.hlsl"
	float4 color;
	Texture2D albedo, matcap;
	SamplerState sampler_albedo, sampler_matcap;
	float4 Shade(SurfaceInput input, LightingContext context)
	{
		float4 base = LS_InstanceColor(color) * input.color * albedo.Sample(sampler_albedo, input.uv);
		float2 uv = mul((float3x3)LS_MATRIX_V, context.normalWS).xy * 0.5 + 0.5;
		return float4(base.rgb * matcap.Sample(sampler_matcap, uv).rgb, base.a);
	}
	ENDHLSL
}
)";

	// Project the texture along the local Y axis of a unit cube. The back faces
	// cover the receiver even when the camera is inside the projection volume.
	inline const std::string decal = R"(Shader "Lightsteam/Decal"
{
	Properties
	{
		color ("Tint", Color) = (1, 1, 1, 1)
		albedo ("Decal", 2D) = "white"
		angleFade ("Reject grazing surfaces", Range(0, 0.95)) = 0.2
		normalMap ("Normal map", 2D) = "bump"
		normalScale ("Normal strength", Float) = 1
		metallic ("Metallic", Range(0, 1)) = 0
		roughness ("Roughness", Range(0, 1)) = 0.5
		metallicRoughness ("Metallic B, roughness G", 2D) = "white"
	}
	Blend SrcAlpha OneMinusSrcAlpha
	ZWrite Off
	HLSLPROGRAM
	#pragma surface Shade
	#include "Lightsteam.hlsl"
	float4x4 projector;
	float4 color;
	float angleFade, normalScale, metallic, roughness, projectFromDepth;
	Texture2D albedo, normalMap, metallicRoughness;
	SamplerState sampler_albedo, sampler_normalMap, sampler_metallicRoughness;
	float4 Shade(SurfaceInput input, inout LightingContext context)
	{
		[branch] if (projectFromDepth > .5)
		{
			float2 screen = GetScreenUV(input.position.xy);
			float depth = SampleSceneDepth(screen);
			float3 position = ReconstructWorldPosition(screen, depth);
			float3 face = LS_Unit(cross(ddx(position), ddy(position)));
			if (depth >= 1) discard;
			if (dot(face, context.viewWS) < 0) face = -face;
			context = GetLightingContext(position, face, input.position.xy);
		}
		float3 local = mul(projector, float4(context.positionWS, 1)).xyz;
		float3 normal = context.normalWS;
		float alignment = abs(dot(normal, LS_Unit(projector[1].xyz)));
		if (any(abs(local) > .5) || alignment <= angleFade) discard;
		float2 uv = local.xz + .5;
		float4 mark = albedo.Sample(sampler_albedo, uv) * color;
		mark.a *= smoothstep(angleFade, angleFade + .05, alignment);

		// The rows of the projector give the world-space gradients of U and V.
		// Orient the tangent along increasing U, including mirrored projections.
		float3 tangent = LS_Unit(cross(normal, projector[2].xyz));
		if (dot(tangent, projector[0].xyz) < 0) tangent = -tangent;
		float signV = dot(cross(normal, tangent), projector[2].xyz) < 0 ? -1 : 1;
		float3 normalTS = UnpackNormal(normalMap.Sample(sampler_normalMap, uv), normalScale);
		context.normalWS = TangentToWorld(normalTS, normal, float4(tangent, signV));
		float2 factors = metallicRoughness.Sample(sampler_metallicRoughness, uv).bg;
		PBRSurface surface;
		surface.albedo = mark.rgb;
		surface.metallic = metallic * factors.x;
		surface.roughness = FilterRoughness(roughness * factors.y, context.normalWS);
		surface.occlusion = 1;
		surface.emission = 0;
		return float4(ShadePBR(context, surface), mark.a);
	}
	ENDHLSL
}
)";

	inline const std::string waterTemplate = R"(Shader "Custom/NewShader"
{
	Properties
	{
		color ("Water tint and opacity", Color) = (0.04, 0.42, 0.51, 0.62)
		reflectionTint ("Reflection tint", Color) = (0.68, 0.90, 1, 1)
		waveHeight ("Wave height", Range(0, 1)) = 0.1
		wavelength ("Wavelength", Range(0.1, 20)) = 3
		waveSpeed ("Wave speed", Float) = 0.7
		roughness ("Ripple roughness", Range(0, 1)) = 0.22
		distortion ("Refraction", Range(0, 0.1)) = 0.015
		shoreFade ("Shore fade", Range(0, 2)) = 0.12
	}

	Blend SrcAlpha OneMinusSrcAlpha
	Cull Off
	ZWrite Off
	HLSLPROGRAM
	#pragma surface Shade
	#pragma deform Waves
	#define LS_CUSTOM_FOG
	#pragma bounds 1.35
	#include "Lightsteam.hlsl"

	float4 color, reflectionTint;
	float waveHeight, wavelength, waveSpeed, roughness, distortion, shoreFade;

	// Use a subdivided XZ plane. Differentiate the two waves for a matching normal.
	void Waves(inout SurfaceVertex vertex, float time)
	{
		float2 along = float2(0.8, 0.6);
		float2 across = float2(-0.6, 0.8);
		float k = 6.2831853 / max(wavelength, 0.001);
		float phase = k * (dot(vertex.position.xz, along) - time * waveSpeed);
		float ripple = k * (1.9 * dot(vertex.position.xz, across) - time * waveSpeed * 1.35);
		vertex.position.y += waveHeight * (sin(phase) + 0.35 * sin(ripple));
		float2 slope = k * waveHeight * (cos(phase) * along + 0.35 * 1.9 * cos(ripple) * across);
		vertex.normal = normalize(float3(-slope.x, 1, -slope.y));
		vertex.tangent = float4(normalize(float3(1, slope.x, 0)), -1);
	}

	float4 Shade(SurfaceInput input, LightingContext context)
	{
		float fresnel = 0.02 + 0.98 * RimFactor(context, 5);
		float3 diffuse = GetIndirectDiffuse(context);
		float3 glints = 0;
		float power = lerp(256, 8, saturate(roughness));
		float3 reflected = reflect(-context.viewWS, context.normalWS);
		for (int i = 0; i < GetLightCount(context); i++)
		{
			LightSample light = GetLight(i, context);
			float facing = saturate(dot(context.normalWS, light.direction));
			diffuse += light.color * facing;
			float highlight = pow(saturate(dot(reflected, light.direction)), power);
			glints += light.color * (facing * highlight);
		}
		float3 sky = reflectionTint.rgb * (0.25 + SampleReflection(context, roughness));
		float3 water = lerp(color.rgb * diffuse, sky, fresnel) + glints;
		// The copied background already includes its own fog.
		water = ApplySurfaceFog(water, context);
		float opacity = lerp(color.a, 1, fresnel);
		if (HasSceneColor() && distortion > 0)
		{
			float2 uv = GetScreenUV(input.position.xy);
			float2 warped = uv + mul((float3x3)LS_MATRIX_V, context.normalWS).xy * distortion;
			if (SampleSceneDepth(warped) <= input.position.z) warped = uv;
			water = lerp(SampleSceneColor(warped).rgb, water, opacity);
			opacity = 1;
		}
		return float4(water, opacity * SoftIntersection(input.position, shoreFade));
	}
	ENDHLSL
}
)";

	inline const std::string generatorStage = R"(
struct LS_Dispatch
{
	uint2 size;
	float time;
	float parameter;
};
[[vk::push_constant]] ConstantBuffer<LS_Dispatch> LS_Parameters;
[[vk::binding(0, 0)]] [[vk::image_format("rgba8")]] RWTexture2D<float4> LS_Output;

[numthreads(8, 8, 1)]
void LS_Generate(uint3 thread : SV_DispatchThreadID)
{
	if (any(thread.xy >= LS_Parameters.size)) return;
	float2 uv = (float2(thread.xy) + 0.5) / float2(LS_Parameters.size);
	LS_Output[thread.xy] = LS_GENERATOR(uv, LS_Parameters.time, LS_Parameters.parameter);
}
)";

	inline const std::string generatorTemplate = R"(Shader "Custom/NewShader"
{
	HLSLPROGRAM
	#pragma generate Generate

	float4 Generate(float2 uv, float time, float parameter)
	{
		float radius = length(uv - 0.5);
		float wave = 0.5 + 0.5 * cos(radius * 40 - time * 3 + parameter);
		return float4(lerp(float3(0.01, 0.03, 0.12), float3(0.1, 0.65, 0.8), wave), 1);
	}
	ENDHLSL
}
)";

	inline const std::string fullscreenTemplate = R"(Shader "Custom/NewShader"
{
	Properties
	{
		tint ("Tint and strength", Color) = (1, 1, 1, 1)
		brightness ("Brightness", Range(0, 4)) = 1
		depthMix ("Show depth", Range(0, 1)) = 0
	}

	Cull Off
	ZWrite Off
	HLSLPROGRAM
	#pragma vertex vert
	#pragma fragment frag
	#pragma lighting
	#include "Lightsteam.hlsl"

	float4 tint;
	float brightness, depthMix;
	Texture2D source;
	SamplerState sampler_source;
	Texture2D<float> sceneDepth;
	SamplerState sampler_sceneDepth;

	struct Varyings
	{
		float4 position : SV_Position;
		float2 uv : TEXCOORD0;
	};

	Varyings vert(float3 position : POSITION)
	{
		Varyings output;
		output.position = float4(position.xy, 0, 1);
		output.uv = position.xy * 0.5 + 0.5;
		return output;
	}

	float4 frag(Varyings input) : SV_Target
	{
		float4 pixel = SampleSceneColor(source, sampler_source, input.uv);
		float3 graded = pixel.rgb * tint.rgb * brightness;
		if (depthMix > 0)
		{
			float depth = SampleSceneDepth(sceneDepth, sampler_sceneDepth, input.uv);
			graded = lerp(graded, depth.xxx * (pixel.a * LS_PreExposure()), saturate(depthMix));
		}
		return float4(lerp(pixel.rgb, graded, saturate(tint.a)), pixel.a);
	}
	ENDHLSL
}
)";

	inline const std::string surfaceTemplate = R"(Shader "Custom/NewShader"
{
	Properties
	{
		tint ("Tint", Color) = (1, 1, 1, 1)
		albedo ("Albedo", 2D) = "white"
		cutoff ("Alpha cutoff", Range(0, 1)) = 0
	}

	HLSLPROGRAM
	#pragma surface Shade
	#include "Lightsteam.hlsl"

	float4 tint;
	float cutoff;
	Texture2D albedo;
	SamplerState sampler_albedo;

	float4 Shade(SurfaceInput input, LightingContext context)
	{
		float4 base = albedo.Sample(sampler_albedo, input.uv) * tint;
		clip(base.a - cutoff);
		float3 lighting = GetIndirectDiffuse(context);
		for (int i = 0; i < GetLightCount(context); i++)
		{
			LightSample light = GetLight(i, context);
			float band = step(0.5, dot(context.normalWS, light.direction));
			lighting += band * light.color;
		}
		return float4(base.rgb * lighting, base.a);
	}
	ENDHLSL
}
)";
}
