Shader "Lightsteam/Decal"
{
	Properties
	{
		[BaseColor] color ("Tint", Color) = (1, 1, 1, 1)
		[Albedo] albedo ("Decal", 2D) = "white"
		angleFade ("Reject grazing surfaces", Range(0, 0.95)) = 0.2
		edgeFade ("Edge softness", Range(0, 0.5)) = 0
		[Emission] emission ("Emission", Color) = (0, 0, 0, 1)
		[NormalMap] normalMap ("Normal map", 2D) = "bump"
		normalScale ("Normal strength", Float) = 1
		[Metallic] metallic ("Metallic", Range(0, 1)) = 0
		[Roughness] roughness ("Roughness", Range(0, 1)) = 0.5
		[MetallicRoughness] metallicRoughness ("Metallic B, roughness G", 2D) = "white"
	}
	Blend SrcAlpha OneMinusSrcAlpha
	ZWrite Off
	HLSLPROGRAM
	#pragma surface Shade
	#pragma feature decal
	#include "Lightsteam.hlsl"
	float4x4 projector;
	float4 color, emission;
	float edgeFade;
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
		if (edgeFade > 0)
		{
			float2 edge = 0.5 - abs(local.xz);
			mark.a *= smoothstep(0, edgeFade, min(edge.x, edge.y));
		}
		if (mark.a <= 0) discard;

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
		surface.emission = mark.rgb * emission.rgb;
		return float4(ShadePBR(context, surface), mark.a);
	}
	ENDHLSL
}
