#ifndef LIGHTSTEAM_CORE_INCLUDED
#define LIGHTSTEAM_CORE_INCLUDED

#include "ShaderLibrary/Math.hlsl"

struct LightsteamLightData
{
	float4 position;
	float4 direction;
	float4 color;
	float4 spot;
};

struct LightsteamIrradianceProbe
{
	float4 light;
	float4 positive;
	float4 negative;
	uint4 direction;
};

struct LightsteamLocalFog
{
	float4 centerDensity;
	float4 extentsFade;
	float4 color;
};

[[vk::binding(0, 0)]] cbuffer LightsteamView
{
	float4x4 LS_MATRIX_V;
	float4x4 LS_MATRIX_P;
	float4x4 LS_MATRIX_VP;
	float4 _Time; // t / 20, t, t * 2, t * 3
	float4 LS_CameraPosition;
	float4 _ScreenParams; // width, height, 1 + 1 / width, 1 + 1 / height
	float4 LS_Ambient;
	uint4 LS_LightCount; // Light count, sun ID, equal-priority probe blending, reserved
	LightsteamLightData LS_Lights[32];
	float4 LS_Style; // Profile, orthographic, ink capture, HDR storage scale
	float4 LS_Grid;
	float4 LS_Raster;
	float4x4 LS_ShadowVP[28];
	float4 LS_ShadowSettings[28];
	float4 LS_ShadowRect[28];
	float4 LS_ShadowControl[28];
	float4 LS_Shadow;
	float4 LS_EnvironmentSettings;
	float4 LS_RevealControl;
	float4 LS_Reveal[8];
	float4 LS_ProbeCenter[2]; // World position and intensity
	float4 LS_ProbeExtents[2]; // Half size and inward blend distance
	float4 LS_Fog; // Density, base height, height falloff
	float4 LS_FogColor;
	float4 LS_Occlusion; // Strength, world radius, samples, debug mode
	float4 LS_SceneInputs; // Opaque color and depth availability
	float4 LS_Detail; // GTAO, contact distance, PCSS search size, SSR weight
	float4 LS_ContactRay;
	uint4 LS_RayLights;
	float4 LS_RaySettings;
	float4x4 LS_ProbeProjection[2];
	float4 LS_ProbePlane[2];
	float4 LS_EnvironmentTint;
	float4 LS_WorldSun;
	float4 LS_WorldRadiance;
	float4 LS_WorldSky;
	float4 LS_WorldFog;
	float4 LS_CloudLayer;
	LightsteamLocalFog LS_LocalFog[4];
	float4 LS_GIGrid;
	float4 LS_GIVolumes[2];
	LightsteamIrradianceProbe LS_GIProbes[154];
	float4 LS_SkyIrradiance[7];
};

float LS_PreExposure()
{
	return LS_Style.w > 0 ? LS_Style.w : 1;
}

float3 LS_EncodeRadiance(float3 color)
{
	return clamp(color * LS_PreExposure(), -65504, 65504);
}

#if defined(LIGHTSTEAM_EXTENDED) && LS_PASS == 5
struct LightsteamInstance
{
	float4x4 objectToWorld;
	float4x4 worldToObject;
	float4x4 previousMVP;
	float4 settings;
	float4 lightmapST;
	float4 indirect;
	float4 tint;
};

[[vk::binding(0, 2)]] cbuffer LightsteamInstances
{
	LightsteamInstance LS_Instances[64];
};

static uint LS_Instance;
#define LS_ObjectToWorld (LS_Instances[LS_Instance].objectToWorld)
#define LS_WorldToObject (LS_Instances[LS_Instance].worldToObject)
#define LS_PreviousMVP (LS_Instances[LS_Instance].previousMVP)
#define LS_ObjectSettings (LS_Instances[LS_Instance].settings)
#define LS_LightmapST (LS_Instances[LS_Instance].lightmapST)
#define LS_Indirect (LS_Instances[LS_Instance].indirect)
#else
[[vk::binding(0, 2)]] cbuffer LightsteamObject
{
	float4x4 LS_ObjectToWorld;
	float4x4 LS_WorldToObject;
	float4x4 LS_PreviousMVP;
	float4 LS_ObjectSettings;
	float4 LS_LightmapST;
	float4 LS_Indirect;
};
#endif

#define _WorldSpaceCameraPos (LS_CameraPosition.xyz)

float3 ObjectToWorldPos(float3 position)
{
	return mul(LS_ObjectToWorld, float4(position, 1)).xyz;
}

float4 WorldToClipPos(float3 position)
{
	return mul(LS_MATRIX_VP, float4(position, 1));
}

float4 ObjectToClipPos(float3 position)
{
	return WorldToClipPos(ObjectToWorldPos(position));
}

float3 ObjectToWorldDir(float3 direction)
{
	return LS_Unit(mul((float3x3)LS_ObjectToWorld, direction));
}

float3 ObjectToWorldNormal(float3 normal)
{
	return LS_Unit(mul(normal, (float3x3)LS_WorldToObject));
}

float3 GetViewDirectionWS(float3 positionWS)
{
	return LS_Style.y > 0.5 ? LS_MATRIX_V[2].xyz : LS_Unit(_WorldSpaceCameraPos - positionWS);
}

float3 WorldSpaceViewDir(float3 position)
{
	return GetViewDirectionWS(position);
}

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
		return float4(SRGBToLinear(srgb), 1);
	}
	float scaled = depth * 255;
	return float4(primary, 1 - primary, frac(scaled), floor(scaled) / 255);
}

float4 LS_InstanceColor(float4 value)
{
#if defined(LIGHTSTEAM_EXTENDED) && LS_PASS == 5
	float4 tint = LS_Instances[LS_Instance].tint;
	if (tint.a >= 0) return tint;
#endif
	return value;
}

int GetSurfaceStyle()
{
	return int(LS_Style.x);
}

float4 SelectionMask(float depth)
{
	return LS_SelectionMask(depth, LS_ObjectSettings.w);
}

// A material that never asks for reflections can skip its glossy ray. For
// several lobes, trace the narrowest unless the author explicitly overrides it.
#if !defined(LS_DISABLE_RAYS) && LS_PASS == 4
static float LS_CapturedRoughness = 1;
static bool LS_HasRoughnessOverride = false;
#endif

void LS_RequestReflection(float roughness)
{
#if !defined(LS_DISABLE_RAYS) && LS_PASS == 4
	if (!LS_HasRoughnessOverride)
	{
		LS_CapturedRoughness = min(LS_CapturedRoughness, saturate(roughness));
	}
#endif
}

void SetRayRoughness(float roughness)
{
#if !defined(LS_DISABLE_RAYS) && LS_PASS == 4
	LS_CapturedRoughness = saturate(roughness);
	LS_HasRoughnessOverride = true;
#endif
}

float4 CaptureMask(float3 normalWS, float alpha)
{
#if !defined(LS_DISABLE_RAYS) && LS_PASS == 4
	if (LS_RaySettings.w < 0) return float4(normalWS * .5 + .5, LS_CapturedRoughness);
#endif
	if (LS_Style.z > 0) return LS_InkMask(normalWS);
	return float4(normalWS * 0.5 + 0.5, alpha);
}

float3 GetCameraPositionWS()
{
	return LS_CameraPosition.xyz;
}

bool IsOrthographic()
{
	return LS_Style.y > 0.5;
}

float GetTime()
{
	return _Time.y;
}

float3 WorldToObjectPos(float3 positionWS)
{
	return mul(LS_WorldToObject, float4(positionWS, 1)).xyz;
}

float3 WorldToViewPos(float3 positionWS)
{
	return mul(LS_MATRIX_V, float4(positionWS, 1)).xyz;
}

float3 WorldToViewDir(float3 directionWS)
{
	return mul((float3x3)LS_MATRIX_V, directionWS);
}

float4 GetInstanceColor(float4 baseColor)
{
	return LS_InstanceColor(baseColor);
}

#endif
