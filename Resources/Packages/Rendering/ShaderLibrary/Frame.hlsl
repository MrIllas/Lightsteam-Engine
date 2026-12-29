#ifndef LIGHTSTEAM_FRAME_INCLUDED
#define LIGHTSTEAM_FRAME_INCLUDED

#include "ShaderLibrary/Core.hlsl"

[[vk::binding(1, 0)]] ByteAddressBuffer LS_ClusterData;
#ifndef LS_DISABLE_RAYS
[[vk::binding(12, 0)]] ByteAddressBuffer LS_RayResults;
#endif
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

[[vk::binding(11, 0)]] Texture2D<float4> LS_DepthRange;

struct LightingContext
{
	float3 positionWS;
	float3 normalWS;
	float3 geometricNormalWS;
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

// The generated fragment program uses the same BlendMode as its Vulkan pipeline.
[[vk::constant_id(19539)]] const uint LS_FogBlend = 0;
// Vertex lighting and offline evaluation keep the general path by default.
[[vk::constant_id(19540)]] const uint LS_ExtendedLighting = 1;

#endif
