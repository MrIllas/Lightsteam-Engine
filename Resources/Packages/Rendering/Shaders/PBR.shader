Shader "Lightsteam/PBR"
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
	}

	HLSLPROGRAM
	#pragma surface Shade
	#pragma feature staticCoverage instanceColor vertexColor reflectionReplay materialRoughness
	#include "Lightsteam.hlsl"
	#include "ShaderLibrary/StandardInputs.hlsl"

	float4 Shade(SurfaceInput input, inout LightingContext context)
	{
		float4 base = ReadAlbedo(input);
		clip(base.a - cutoff);
		PBRSurface surface = ReadSurface(input, context, float3(0, 0, 1), base);
		return float4(ShadePBR(context, surface), base.a);
	}
	ENDHLSL
}
