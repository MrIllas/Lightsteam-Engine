Shader "Lightsteam/Layered PBR"
{
	Properties
	{
		[BaseColor] color ("Color", Color) = (1, 1, 1, 1)
		[Albedo] albedo ("Albedo", 2D) = "white"
		[Metallic] metallic ("Metallic", Range(0, 1)) = 0
		[Roughness] roughness ("Roughness", Range(0, 1)) = 0.5

		[MetallicRoughness] metallicRoughness ("Metallic (B), roughness (G)", 2D) = "white"
		[NormalMap] normalMap ("Normal map", 2D) = "bump"
		normalScale ("Normal strength", Float) = 1
		[OcclusionMap] occlusionMap ("Occlusion (R)", 2D) = "white"
		occlusionStrength ("Occlusion strength", Range(0, 1)) = 1
		[Emission] emission ("Emission", Color) = (0, 0, 0, 1)
		[EmissionMap] emissionMap ("Emission map", 2D) = "white"
		[Toggle] useDetailMask ("Mask detail with detail color alpha", Float) = 0
		[Toggle] useDetailColor ("Enable detail color", Float) = 0
		detailColor ("Detail color", 2D) = "gray"
		detailColorTransform ("Detail color scale and offset", Vector) = (4, 4, 0, 0)
		[Toggle] useDetailNormal ("Enable detail normal", Float) = 0
		detailNormal ("Detail normal", 2D) = "bump"
		detailNormalTransform ("Detail normal scale and offset", Vector) = (4, 4, 0, 0)
		detailNormalScale ("Detail normal strength", Float) = 1
		[Cutoff] cutoff ("Alpha cutoff", Range(0, 1)) = 0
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
		heightMap ("Height (R)", 2D) = "white"
		heightScale ("Parallax depth (UV units)", Range(0, 0.15)) = 0
		heightNormal ("Height normal strength", Range(0, 2)) = 0
		[Subsurface] subsurface ("Subsurface scattering", Range(0, 1)) = 0
		scatterRadius ("Scatter radius (world units)", Range(0, 0.1)) = 0.015
		scatterColor ("Scattering profile", Color) = (1, 0.63, 0.46, 1)
		[Transmission] transmission ("Diffuse transmission", Range(0, 1)) = 0
		coat ("Clear coat", Range(0, 1)) = 0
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
		[Ior] ior ("Index of refraction", Range(1, 2.5)) = 1.5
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
	}

	HLSLPROGRAM
	#define LS_CUSTOM_FOG

	#pragma surface Shade
	#pragma feature staticCoverage instanceColor vertexColor reflectionReplay subsurface
	#include "Lightsteam.hlsl"
	#include "ShaderLibrary/LayeredInputs.hlsl"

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
