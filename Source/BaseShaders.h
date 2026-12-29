#pragma once
#include <string>
#include "ShaderLighting.h"
#include "ShaderSurfaces.h"

// HLSL that ships inside the editor. Players receive the compiled results.
namespace InEngineShaders
{
	// The Lightsteam.hlsl include. Its buffers match ViewData and ObjectData in Graphics.h.
	inline const std::string library = R"(#ifndef LIGHTSTEAM_INCLUDED
#define LIGHTSTEAM_INCLUDED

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
	return normalize(mul((float3x3)LS_ObjectToWorld, direction));
}

float3 ObjectToWorldNormal(float3 normal)
{
	return normalize(mul(normal, (float3x3)LS_WorldToObject));
}

float3 WorldSpaceViewDir(float3 position)
{
	return normalize(_WorldSpaceCameraPos - position);
}

struct Light
{
	float3 direction; // Points toward the light.
	float3 color; // Includes intensity, distance and cone falloff.
};

int GetLightCount()
{
	return (int)LS_LightCount.x;
}

float3 GetAmbientLight()
{
	return LS_Ambient.rgb;
}

)" + atmosphere + R"(

float3 LS_LightRadiance(LightsteamLightData data)
{
	if (LS_WorldSky.x > 0 && LS_WorldSun.w > 0 && data.position.w == 0 && uint(data.spot.w) == LS_LightCount.y)
		return LS_WorldRadiance.rgb;
	return data.color.rgb;
}

float3 LS_RectEdge(float3 a, float3 b)
{
	float3 edge = cross(a, b);
	float sine = max(length(edge), 1e-7);
	return edge * (atan2(sine, dot(a, b)) / sine);
}

void LS_RectFrame(LightsteamLightData data, out float3 h, out float3 v)
{
	float3 n = data.direction.xyz;
	float3 axis = abs(n.y) < .99 ? float3(0, 1, 0) : float3(1, 0, 0);
	float3 basis = normalize(cross(axis, n));
	float s, c;
	sincos(data.position.w - 4, s, c);
	float3 right = basis * c + cross(n, basis) * s;
	h = right * (.5 * data.spot.x);
	v = cross(n, right) * (.5 * data.spot.y);
}

float3 LS_RectIntegral(float3 offset, float3 h, float3 v)
{
	float3 a = normalize(offset + h - v);
	float3 b = normalize(offset - h - v);
	float3 d = normalize(offset + h + v);
	float3 e = normalize(offset - h + v);
	return LS_RectEdge(a, b) + LS_RectEdge(b, e) + LS_RectEdge(e, d) + LS_RectEdge(d, a);
}

// Integrate incident direction over the rectangle's solid angle. The resulting
// vector carries projected area and gives a representative direction for BRDFs.
float LS_Rectangle(LightsteamLightData data, float3 offset, inout float3 direction)
{
	float3 n = data.direction.xyz;
	if (dot(offset, n) >= -1e-5) return 0;
	float area = max(1e-6, data.spot.x * data.spot.y);
	float squared = dot(offset, offset);
	if (squared > 10000 * dot(data.spot.xy, data.spot.xy)) return -dot(direction, n) / squared;
	float3 h, v;
	LS_RectFrame(data, h, v);
	float3 total = LS_RectIntegral(offset, h, v);
	float magnitude = length(total);
	direction = total / max(magnitude, 1e-7);
	return magnitude * .5 / area;
}

// Approximate the narrow GGX lobe with a linearly transformed cosine around
// the reflection ray. Its peak 1 / (4 pi alphaX alphaY) matches GGX at normal
// incidence. Integrating the polygon preserves the shape of the emitter even
// for very smooth surfaces. Wide lobes use the representative direction.
float LS_RectSpecular(LightsteamLightData data, float3 positionWS, float3 reflection, float3 tangent,
	float2 axes, float solidAngle, float baseline)
{
	float width = sqrt(axes.x * axes.y);
	if (width >= .42 || solidAngle < 1e-6) return baseline;
	float3 x = tangent - reflection * dot(tangent, reflection);
	if (dot(x, x) < .00001)
		x = cross(abs(reflection.y) < .99 ? float3(0, 1, 0) : float3(1, 0, 0), reflection);
	x = normalize(x);
	float3 y = cross(reflection, x);
	float3x3 warp = float3x3(x / (2 * axes.x), y / (2 * axes.y), reflection);
	float3 h, v;
	LS_RectFrame(data, h, v);
	float3 center = data.position.xyz - positionWS;
	float3 integral = LS_RectIntegral(mul(warp, center), mul(warp, h), mul(warp, v));
	float fraction = saturate(integral.z * (0.5 / 3.14159265));
	return lerp(fraction / solidAngle, baseline, smoothstep(.16, .42, width));
}

Light GetLight(int index, float3 position)
{
	LightsteamLightData data = LS_Lights[index];
	Light light;
	light.direction = -data.direction.xyz;
	light.color = LS_LightRadiance(data);
	if (LS_CloudLayer.z > 0 && data.position.w == 0 && uint(data.spot.w) == LS_LightCount.y)
		light.color *= lerp(1, LS_CloudTransmission(position, light.direction, LS_WorldSky, LS_CloudLayer), LS_CloudLayer.z);
	if (data.position.w > 0)
	{
		float3 offset = data.position.xyz - position;
		float squared = max(dot(offset, offset), 0.0001);
		light.direction = offset / sqrt(squared);
		float ratio = squared / (data.color.w * data.color.w);
		float fade = saturate(1 - ratio * ratio);
		float cone = saturate(dot(-light.direction, data.direction.xyz) * data.spot.x + data.spot.y);
		float attenuation = cone * cone / squared;
		[branch] if (data.spot.z == 3) attenuation = LS_Rectangle(data, offset, light.direction);
		light.color *= fade * fade * attenuation;
	}
	return light;
}

// Diffuse light from every light plus the scene ambient color.
float3 ShadeDiffuse(float3 position, float3 normal)
{
	float3 total = GetAmbientLight();
	for (int i = 0; i < GetLightCount(); i++)
	{
		Light light = GetLight(i, position);
		total += light.color * saturate(dot(normal, light.direction));
	}
	return total;
}

// Blinn-Phong highlights from every light. Smoothness goes from 0 to 1.
float3 ShadeSpecular(float3 position, float3 normal, float smoothness)
{
	float3 view = WorldSpaceViewDir(position);
	float power = exp2(1 + 10 * smoothness);
	float3 total = 0;
	for (int i = 0; i < GetLightCount(); i++)
	{
		Light light = GetLight(i, position);
		float facing = saturate(dot(normal, light.direction));
		float highlight = saturate(dot(normal, normalize(light.direction + view)));
		total += light.color * facing * pow(max(highlight, 0.0001), power);
	}
	return total;
}

)" + lighting + R"(
#endif
)";

	inline const std::string lit = R"(Shader "Lightsteam/Lit"
{
	Properties
	{
		color ("Color", Color) = (1, 1, 1, 1)
		albedo ("Albedo", 2D) = "white"
		specular ("Specular", Range(0, 1)) = 0.1
		smoothness ("Smoothness", Range(0, 1)) = 0.5
		emission ("Emission", Color) = (0, 0, 0, 1)
	}

	HLSLPROGRAM
	#pragma surface Shade
	#include "Lightsteam.hlsl"

	float4 color;
	float specular;
	float smoothness;
	float4 emission;
	Texture2D albedo;
	SamplerState sampler_albedo;

	float4 Shade(SurfaceInput input, LightingContext context)
	{
		float4 base = albedo.Sample(sampler_albedo, input.uv) * LS_InstanceColor(color);
		float power = exp2(1 + 10 * smoothness);
		// Keep the Standard Lit response of existing projects.
		float3 diffuse = HasBakedDiffuse(context) ? GetIndirectDiffuse(context) :
			GetAmbientLight() * GetAmbientOcclusion(context);
		float3 highlights = 0;
		for (int i = 0; i < GetLightCount(context); i++)
		{
			LightSample light = GetLight(i, context);
			float facing = saturate(dot(context.normalWS, light.direction));
			float3 h = LS_Unit(context.viewWS + light.direction);
			float highlight = saturate(dot(context.normalWS, h));
			diffuse += light.color * facing;
			highlights += light.color * facing * pow(max(highlight, 0.0001), power);
		}
		return float4(base.rgb * diffuse + specular * highlights + emission.rgb, base.a);
	}
	ENDHLSL
}
)";

	inline const std::string unlit = R"(Shader "Lightsteam/Unlit"
{
	Properties
	{
		color ("Color", Color) = (1, 1, 1, 1)
		albedo ("Albedo", 2D) = "white"
		cutoff ("Alpha cutoff", Range(0, 1)) = 0
		uvTransform ("Albedo UV scale and offset", Vector) = (1, 1, 0, 0)
		uvRotation ("Albedo rotation in radians", Float) = 0
		[Toggle] albedoUV ("Albedo uses UV1", Float) = 0
		[Toggle] vertexColor ("Multiply vertex color", Float) = 0
	}

	HLSLPROGRAM
	#pragma surface Shade
	#include "Lightsteam.hlsl"

	float4 color, uvTransform;
	float cutoff, uvRotation, albedoUV, vertexColor;
	Texture2D albedo;
	SamplerState sampler_albedo;

	float4 Shade(SurfaceInput input, LightingContext context)
	{
		float2 uv = TransformUV(albedoUV > 0.5 ? input.uv1 : input.uv, uvTransform, uvRotation);
		float4 base = albedo.Sample(sampler_albedo, uv) * LS_InstanceColor(color);
		if (vertexColor > 0.5) base *= input.color;
		clip(base.a - cutoff);
		return base;
	}
	ENDHLSL
}
)";

	inline const std::string shadow = R"(Shader "Lightsteam/Shadow"
{
	HLSLPROGRAM
	#pragma vertex vert
	#pragma fragment frag
	#include "Lightsteam.hlsl"

	float4 vert(float3 position : POSITION) : SV_Position
	{
		return ObjectToClipPos(position);
	}

	void frag()
	{
	}
	ENDHLSL
}
)";

	inline const std::string depthRange = R"(Shader "Lightsteam/Depth Range"
{
	Cull Off
	ZWrite Off
	HLSLPROGRAM
	#pragma vertex vert
	#pragma fragment frag
	#pragma lighting
	#include "Lightsteam.hlsl"
	float4 vert(float3 position : POSITION) : SV_Position
	{
		return float4(position.xy, 0, 1);
	}
	float4 frag(float4 position : SV_Position) : SV_Target
	{
		uint w, h;
		LS_OpaqueDepth.GetDimensions(w, h);
		int2 cell = int2(position.xy);
		int offset = int(LS_SceneInputs.w);
		if (cell.y < offset) return LS_DepthRange.Load(int3(cell, 0));
		int2 start = (cell - int2(0, offset)) * 4;
		if (offset > 0)
		{
			int2 extent = int2(LS_Detail.z, offset - int(LS_Detail.x));
			if (any(start >= extent)) return 0;
			float2 bounds = float2(65504, 0);
			[unroll] for (int j = 0; j < 16; ++j)
			{
				int2 sampleAt = min(start + int2(j % 4, j / 4), extent - 1);
				sampleAt.y += int(LS_Detail.x);
				float2 range = LS_DepthRange.Load(int3(sampleAt, 0)).rg;
				bounds.x = min(bounds.x, range.x);
				bounds.y = max(bounds.y, range.y);
			}
			return float4(bounds, 0, 1);
		}
		if (start.y >= h) return 0;
		float low = 65504;
		float high = 0;
		[unroll] for (int i = 0; i < 16; ++i)
		{
			int2 pixel = min(start + int2(i % 4, i / 4), int2(w, h) - 1);
			float eye = LinearEyeDepth(LS_OpaqueDepth.Load(int3(pixel, 0)));
			low = min(low, eye);
			high = max(high, eye);
		}
		return float4(low, min(high, 65504), 0, 1);
	}
	ENDHLSL
}
)";

	inline const std::string occlusion = R"(Shader "Lightsteam/Occlusion"
{
	Cull Off
	ZWrite Off
	HLSLPROGRAM
	#pragma vertex vert
	#pragma fragment frag
	#pragma lighting
	#include "Lightsteam.hlsl"

	float4 vert(float3 position : POSITION) : SV_Position
	{
		return float4(position.xy, 0, 1);
	}

	float3 Slope(int2 pixel, int2 stepXY, int2 size, float depth, float3 center)
	{
		// Choose the side nearest in depth to avoid normals spanning a silhouette.
		int2 a = max(pixel - stepXY, 0);
		int2 b = min(pixel + stepXY, size - 1);
		float za = LS_OcclusionDepth.Load(int3(a, 0)).x;
		float zb = LS_OcclusionDepth.Load(int3(b, 0)).x;
		bool left = any(a != pixel) && (all(b == pixel) || abs(za - depth) < abs(zb - depth));
		float z = left ? za : zb;
		float2 uv = ((left ? a : b) + .5) / size;
		float3 delta = ReconstructWorldPosition(uv, z < 1 ? z : depth) - center;
		return left ? -delta : delta;
	}

	float4 frag(float4 position : SV_Position) : SV_Target
	{
		uint w, h;
		LS_OcclusionDepth.GetDimensions(w, h);
		int2 size = int2(w, h);
		int2 pixel = min(int2(position.xy / LS_Raster.zw * size), size - 1);
		float depth = LS_OcclusionDepth.Load(int3(pixel, 0)).x;
		if (depth >= 1) return float4(1, 0, 0, 0);
		float2 uv = (pixel + .5) / size;
		float3 center = ReconstructWorldPosition(uv, depth);
		float3 dx = Slope(pixel, int2(1, 0), size, depth, center);
		float3 dy = Slope(pixel, int2(0, 1), size, depth, center);
		float3 normalWS = LS_Unit(cross(dx, dy));
		if (dot(normalWS, GetViewDirectionWS(center)) < 0) normalWS = -normalWS;
		float eye = LinearEyeDepth(depth);
		float visibility = LS_ComputeOcclusion(uv, center, normalWS, eye, size);
		return float4(visibility, min(eye, 65504), LS_ContactVisibility(center, normalWS), 0);
	}
	ENDHLSL
}
)";

	inline const std::string bloom = R"(Shader "Lightsteam/Bloom"
{
	Cull Off
	ZWrite Off
	HLSLPROGRAM
	#pragma vertex vert
	#pragma fragment frag

	Texture2D source;
	SamplerState sampler_source;
	float4 filterParams; // Source texel size, bright threshold (-1 after prefilter), scatter

	struct Varyings
	{
		float4 position : SV_Position;
		float2 uv : TEXCOORD0;
	};

	Varyings vert(float3 position : POSITION)
	{
		Varyings output;
		output.position = float4(position.xy, 0, 1);
		output.uv = position.xy * .5 + .5;
		return output;
	}

	float3 ReadBloom(float2 uv)
	{
		float3 color = max(0, source.SampleLevel(sampler_source, uv, 0).rgb);
		float threshold = filterParams.z;
		if (threshold < 0) return color;
		float intensity = dot(color, float3(.2126, .7152, .0722));
		float knee = max(.0001, threshold * .35);
		float soft = clamp(intensity - threshold + knee, 0, 2 * knee);
		float bright = max(soft * soft / (4 * knee), intensity - threshold);
		return color * (bright / max(.0001, intensity));
	}

	float4 frag(Varyings input) : SV_Target
	{
		float2 stepUV = .5 * filterParams.xy;
		float3 sum = ReadBloom(input.uv - stepUV) + ReadBloom(input.uv + stepUV);
		sum += ReadBloom(input.uv + float2(stepUV.x, -stepUV.y));
		sum += ReadBloom(input.uv + float2(-stepUV.x, stepUV.y));
		return float4(.25 * sum, filterParams.w);
	}
	ENDHLSL
}
)";

	inline const std::string temporal = R"(Shader "Lightsteam/Temporal"
{
	Cull Off
	HLSLPROGRAM
	#pragma vertex vert
	#pragma fragment frag

	Texture2D source;
	SamplerState sampler_source;
	Texture2D previousImage;
	SamplerState sampler_previousImage;
	Texture2D<float> sceneDepth;
	Texture2D<float> previousDepth;
	Texture2D<float> vectorDepth;
	Texture2D vectors;
	float4 raster; // width, height, jitter X and Y in UV space
	float4 outputGrid; // width, height, history validity, orthographic
	float4 encoding; // History to current scale, current scale
	float4 skyX, skyY, skyZ;

	float3 ToYCoCg(float3 rgb)
	{
		return float3(dot(rgb, float3(.25, .5, .25)), .5 * (rgb.r - rgb.b), .25 * (2 * rgb.g - rgb.r - rgb.b));
	}

	float3 FromYCoCg(float3 color)
	{
		return float3(color.x + color.y - color.z, color.x + color.z, color.x - color.y - color.z);
	}

	// Five bilinear samples approximate a Catmull-Rom reconstruction. Omit
	// the four low-weight corners and renormalize so a flat field stays flat.
	float4 FilterHistory(float2 uv)
	{
		float2 pixel = uv * outputGrid.xy - .5;
		float2 center = floor(pixel);
		float2 t = pixel - center;
		float2 left = -.5 * t * (1 - t) * (1 - t);
		float2 right = -.5 * t * t * (1 - t);
		float2 middle = 1 - left - right;
		float2 offset = t * (.5 + t * (2 - 1.5 * t)) / middle;
		float2 stepUV = 1 / outputGrid.xy;
		float2 base = (center + .5) * stepUV;
		float2 pos = base + offset * stepUV;
		float4 sum = previousImage.SampleLevel(sampler_previousImage, pos, 0) * (middle.x * middle.y);
		sum += previousImage.SampleLevel(sampler_previousImage, float2(base.x - stepUV.x, pos.y), 0) * (left.x * middle.y);
		sum += previousImage.SampleLevel(sampler_previousImage, float2(base.x + 2 * stepUV.x, pos.y), 0) * (right.x * middle.y);
		sum += previousImage.SampleLevel(sampler_previousImage, float2(pos.x, base.y - stepUV.y), 0) * (middle.x * left.y);
		sum += previousImage.SampleLevel(sampler_previousImage, float2(pos.x, base.y + 2 * stepUV.y), 0) * (middle.x * right.y);
		return sum / (1 - (left.x + right.x) * (left.y + right.y));
	}

	float4 vert(float3 position : POSITION, out float2 uv : TEXCOORD0) : SV_Position
	{
		uv = position.xy * .5 + .5;
		return float4(position.xy, 0, 1);
	}

	float4 frag(float2 uv : TEXCOORD0, out float depth : SV_Depth) : SV_Target
	{
		float2 sampleUV = uv + raster.zw;
		int2 at = clamp(int2(sampleUV * raster.xy), 0, int2(raster.xy) - 1);
		float4 current = source.SampleLevel(sampler_source, sampleUV, 0);
		depth = sceneDepth.Load(int3(at, 0));
		if (!outputGrid.z || current.a <= 0) return current;
		float4 velocity = vectors.Load(int3(at, 0));
		float tested = vectorDepth.Load(int3(at, 0));
		bool sky = depth >= 1 && tested >= 1 && velocity.w == 0;
		bool transparent = velocity.w > 0 && velocity.w < .99;
		float2 priorUV = uv - velocity.xy;
		if (sky)
		{
			float3 ray = float3(2 * uv - 1, 1);
			float z = dot(skyZ.xyz, ray);
			if (z <= 0) return current;
			priorUV = .5 + .5 * float2(dot(skyX.xyz, ray), dot(skyY.xyz, ray)) / z;
		}
		else if (velocity.w <= 0 || tested > depth + 2e-6 || (!transparent && abs(tested - depth) > 2e-6))
			return current;
		if (any(priorUV <= 0) || any(priorUV >= 1)) return current;
		float prior = previousDepth.Load(int3(int2(priorUV * outputGrid.xy), 0));
		float expected = 1 - velocity.z;
		float tolerance = outputGrid.w > .5 ? .0003 : max(2e-6, velocity.z * .012);
		// Glass generally leaves the opaque background's depth in both frames.
		// Reject a foreground occluder, but allow a surface behind the glass.
		if (sky && prior < 1) return current;
		if (prior < expected - tolerance || (!transparent && prior > expected + tolerance)) return current;

		float movement = length((uv - priorUV) * outputGrid.xy);
		bool upscale = any(outputGrid.xy > raster.xy);
		float4 history;
		[branch] if (upscale && movement > .01) history = FilterHistory(priorUV);
		else history = previousImage.SampleLevel(sampler_previousImage, priorUV, 0);
		float coverage = saturate(1 - 4 * abs(current.a - saturate(history.a)));
		if (coverage <= 0) return current;
		// Limit history in luminance and chroma separately. A very bright moving
		// highlight should not open a wide RGB interval for stale saturated colors.
		float3 center = ToYCoCg(current.rgb);
		float3 low = center, high = center;
		float3 sum = 0, squares = 0;
		[unroll] for (int y = -1; y <= 1; ++y)
		{
			[unroll] for (int x = -1; x <= 1; ++x)
			{
				int2 p = clamp(at + int2(x, y), 0, int2(raster.xy) - 1);
				float3 color = ToYCoCg(source.Load(int3(p, 0)).rgb);
				low = min(low, color);
				high = max(high, color);
				sum += color;
				squares += color * color;
			}
		}
		float3 mean = sum / 9;
		// Recover contrast softened by the low-resolution source filter without
		// introducing halos outside the sampled neighborhood.
		if (upscale)
		{
			center = clamp(center + .16 * (center - mean), low, high);
			current.rgb = max(0, FromYCoCg(center));
		}
		float3 sigma = sqrt(max(0, squares / 9 - mean * mean));
		float3 radius = sigma * lerp(1.75, 1, saturate(movement / 8));
		low = min(center, max(low, mean - radius));
		high = max(center, min(high, mean + radius));
		float3 previousColor = ToYCoCg(history.rgb * encoding.x);
		float3 priorColor = max(0, FromYCoCg(clamp(previousColor, low, high)));
		float delta = length(current.rgb - priorColor) / (.15 * encoding.y + length(current.rgb) + length(priorColor));
		float weight = lerp(.875, .55, saturate(movement / 8));
		if (transparent)
		{
			// A moving blend combines two velocities. Make the current sample
			// dominant and discard history quickly as the background changes.
			weight = lerp(.45, .08, saturate(movement / 3));
			delta *= 4;
		}
		weight *= coverage * (1 - saturate(delta));
		return float4(lerp(current.rgb, priorColor, weight), current.a);
	}
	ENDHLSL
}
)";

	inline const std::string resolve = R"(Shader "Lightsteam/Resolve"
{
	Cull Off
	ZWrite Off
	HLSLPROGRAM
	#pragma vertex vert
	#pragma fragment frag

	Texture2D source;
	SamplerState sampler_source;
	float4 crop;
	float4 effects;
	float4 texel;
	float4 grade;
	float4 finish;
	float4 ink;
	float4 paletteInfo;
	float4 balance; // Temperature, tint, premultiplied input, filtered upscale
	float4 swatch0, swatch1, swatch2, swatch3;
	float4 swatch4, swatch5, swatch6, swatch7;
	float4 swatch8, swatch9, swatch10, swatch11;
	float4 swatch12, swatch13, swatch14, swatch15;
	float4 blackPoint; // lift RGB, local exposure
	float4 midPoint; // inverse gamma RGB, LUT size
	float4 whitePoint; // gain RGB, LUT strength
	float4 focal; // near, far, orthographic, focus distance
	float4 optics; // defocus, motion blur, distortion, chromatic aberration
	float4 film; // grain, seed, velocity jitter
	Texture2D gradingTable;
	SamplerState sampler_gradingTable;
	Texture2D motionField;
	Texture2D<float> motionDepth;
	Texture2D bloomImage;
	SamplerState sampler_bloomImage;
	Texture2D<float> metering;
	Texture2D<float4> inkMask;
	Texture2D<float> inkDepth;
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
		output.uv = crop.xy + (position.xy * 0.5 + 0.5) * crop.zw;
		return output;
	}

	float4 ReadColor(float2 uv)
	{
		return source.SampleLevel(sampler_source, uv, 0);
	}

	float Luminance(float3 color)
	{
		return dot(color, float3(0.2126, 0.7152, 0.0722));
	}

	float Outline(float2 uv)
	{
		float center = sceneDepth.SampleLevel(sampler_sceneDepth, uv, 0);
		float difference = 0;
		float2 offsets[4] = {float2(1, 0), float2(-1, 0), float2(0, 1), float2(0, -1)};
		for (int radius = 1; radius <= int(ink.w); ++radius)
		{
			[unroll]
			for (int i = 0; i < 4; ++i)
			{
				float2 sampleUV = clamp(uv + offsets[i] * radius * texel.xy, .5 * texel.xy, 1 - .5 * texel.xy);
				float other = sceneDepth.SampleLevel(sampler_sceneDepth, sampleUV, 0);
				difference = max(difference, other - center);
			}
		}
		return smoothstep(.015, .08, difference / max(.0001, 1 - center));
	}

	float3 InkNormal(float2 oct)
	{
		float3 n = float3(oct, 1 - abs(oct.x) - abs(oct.y));
		n.xy -= clamp(-n.z, 0, 1) * lerp(-1.0.xx, 1.0.xx, step(0, n.xy));
		return normalize(n);
	}

	float3 Ink(float2 uv, float3 color, float visibleDepth)
	{
		// Temporal reconstruction publishes output-sized depth. The mask remains
		// on the jittered camera raster, so address the exact sample used for depth.
		uint width, height;
		inkMask.GetDimensions(width, height);
		int2 extent = int2(width, height);
		float2 sampleUV = (floor(uv * texel.zw) + .5) * texel.xy + film.zw;
		int2 pixel = clamp(int2(sampleUV * extent), 0, extent - 1);
		float4 center = inkMask.Load(int3(pixel, 0));
		uint mode = uint(center.z) & 3u;
		float depth = inkDepth.Load(int3(pixel, 0));
		// Classify intact surfaces. Discarded wall samples must neither own an
		// outline nor turn into artificial edges on their neighbors.
		if (mode == 1 || depth >= 1 || abs(depth - visibleDepth) > 0.000002) return color;
		float3 normal = InkNormal(center.xy);
		float edge = 0;
		int2 offsets[4] = {int2(1, 0), int2(-1, 0), int2(0, 1), int2(0, -1)};
		for (int radius = 1; radius <= int(ink.w) && edge < 1; ++radius)
		{
			[unroll]
			for (int i = 0; i < 4; ++i)
			{
				int3 other = int3(clamp(pixel + offsets[i] * radius, 0, extent - 1), 0);
				float adjacent = inkDepth.Load(other);
				if (adjacent < depth) continue;
				float4 neighbor = inkMask.Load(other);
				if (any(center.zw != neighbor.zw) || dot(normal, InkNormal(neighbor.xy)) < finish.w)
					edge = 1;
				edge = max(edge, smoothstep(.015, .08, (adjacent - depth) / max(.0001, 1 - depth)));
			}
		}
		float3 tint = mode == 0 ? ink.rgb : (mode == 3 ? 1.0.xxx : 0.0.xxx);
		return lerp(color, tint, finish.y * edge);
	}

	float3 Quantize(float3 color, float2 uv)
	{
		// Choose once per logical pixel, even under a cropped integer upscale.
		const int bayer[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
		uint2 cell = (uint2(uv * texel.zw) + uint2(paletteInfo.zw)) & 3u;
		float threshold = (bayer[cell.x + 4 * cell.y] + 0.5) / 16;
		float dither = paletteInfo.y;
		if (paletteInfo.x <= 0)
		{
			float bands = effects.z - 1;
			float3 values = sqrt(saturate(color)) * bands + (0.5 - threshold) * dither;
			return pow(saturate(round(values) / bands), 2);
		}
		float3 nearest = 0, second = 0;
		float best = 4, runnerUp = 4;
		float4 swatches[16] = {swatch0, swatch1, swatch2, swatch3, swatch4, swatch5, swatch6, swatch7,
			swatch8, swatch9, swatch10, swatch11, swatch12, swatch13, swatch14, swatch15};
		color = saturate(color);
		[unroll]
		for (int i = 0; i < 16; ++i)
		{
			if (i >= int(paletteInfo.x)) break;
			float3 delta = swatches[i].rgb - color;
			float error = dot(delta, delta);
			if (error < best)
			{
				runnerUp = best;
				second = nearest;
				best = error;
				nearest = swatches[i].rgb;
			}
			else if (error < runnerUp)
			{
				runnerUp = error;
				second = swatches[i].rgb;
			}
		}
		if (runnerUp == 4 || dither == 0) return nearest;
		float3 axis = second - nearest;
		float fraction = saturate(dot(color - nearest, axis) / max(0.000001, dot(axis, axis)));
		return fraction * dither > threshold ? second : nearest;
	}

	float EyeDepth(float depth)
	{
		if (focal.z > .5) return lerp(focal.x, focal.y, depth);
		return focal.x * focal.y / max(1e-6, lerp(focal.y, focal.x, depth));
	}

	float4 LensColor(float2 uv)
	{
		float4 pixel = ReadColor(uv);
		if (optics.w > 0)
		{
			float2 radial = uv * 2 - 1;
			float2 shift = radial * dot(radial, radial) * optics.w * texel.xy * 3;
			float4 red = ReadColor(saturate(uv + shift));
			float4 blue = ReadColor(saturate(uv - shift));
			if (abs(red.a - pixel.a) < .01) pixel.r = red.r;
			if (abs(blue.a - pixel.a) < .01) pixel.b = blue.b;
		}
		return pixel;
	}

	float3 LensSample(float2 uv, float3 rgb, float coverage, float eye, float2 offset, float radius)
	{
		float2 sampleUV = clamp(uv + offset * texel.xy, .5 * texel.xy, 1 - .5 * texel.xy);
		float other = EyeDepth(sceneDepth.SampleLevel(sampler_sceneDepth, sampleUV, 0));
		float4 tap = LensColor(sampleUV);
		// Respect silhouettes, including cutouts and the edge of transparent camera targets.
		float accept = 1 - smoothstep(.015, .08, abs(other - eye) / max(.05, eye));
		accept *= 1 - saturate(abs(tap.a - coverage) * 8);
		return lerp(rgb, tap.rgb, accept * saturate(radius));
	}

	float3 BlurLens(float2 uv, float4 pixel, float depth)
	{
		float eye = EyeDepth(depth);
		float radius = min(16, 16 * optics.x * abs(eye - focal.w) / max(.01, eye));
		float2 displacement = 0;
		if (optics.y > 0)
		{
			uint width, height;
			motionField.GetDimensions(width, height);
			int2 size = int2(width, height);
			int2 at = clamp(int2((uv + film.zw) * size), 0, size - 1);
			float4 vectorSample = motionField.Load(int3(at, 0));
			if (vectorSample.w >= .99 && abs(motionDepth.Load(int3(at, 0)) - depth) <= 2e-6)
			{
				displacement = vectorSample.xy * texel.zw * optics.y;
				float span = max(.001, length(displacement));
				displacement *= min(1, 32 / span);
			}
		}
		// Integrate shutter time and aperture in one gather. Every wavelength follows
		// the same path, so enabling one lens effect cannot erase the previous one.
		float blur = max(radius, length(displacement));
		if (blur <= .25) return pixel.rgb;
		float3 sum = pixel.rgb;
		int taps = radius > .25 ? 12 : 8;
		[loop] for (int i = 0; i < taps; ++i)
		{
			float angle = i * 2.39996323;
			float2 disk = float2(cos(angle), sin(angle)) * sqrt((i + .5) / taps);
			float time = (1 + (i * 5) % taps) / float(taps);
			sum += LensSample(uv, pixel.rgb, pixel.a, eye, disk * radius - displacement * time, blur);
		}
		return sum / (taps + 1);
	}

	float LocalStops(float2 uv, float3 straight, float stops)
	{
		float center = log2(max(1e-4, Luminance(straight)));
		float sum = center, total = 1;
		[unroll] for (int i = 0; i < 12; ++i)
		{
			float angle = i * 2.39996323;
			float2 disk = float2(cos(angle), sin(angle)) * ((i + 1) * .006 * texel.w) * texel.xy;
			float4 other = ReadColor(saturate(uv + disk));
			float coverage = balance.z > .5 ? other.a : 1;
			float value = log2(max(1e-4, Luminance(other.rgb) / max(coverage, 1e-4)));
			float weight = exp2(-abs(value - center) * .7) * coverage;
			sum += weight * value;
			total += weight;
		}
		return blackPoint.w * clamp((log2(.18) - sum / total - stops) * .45, -2, 2);
	}

	float3 ApplyTable(float3 color)
	{
		// Horizontal N*N by N strip. Blue selects a slice, red and green address its texels.
		float n = midPoint.w;
		float3 coord = saturate(color) * (n - 1);
		float slice = floor(coord.z);
		float2 uv = (float2(slice * n, 0) + coord.xy + .5) / float2(n * n, n);
		float3 a = gradingTable.SampleLevel(sampler_gradingTable, uv, 0).rgb;
		float3 b = gradingTable.SampleLevel(sampler_gradingTable, uv + float2(1 / n, 0), 0).rgb;
		return lerp(color, lerp(a, b, frac(coord.z)), whitePoint.w);
	}

	float4 FilterEdge(float2 uv, float4 center)
	{
		float2 stepUV = texel.xy;
		float nw = Luminance(ReadColor(uv - stepUV).rgb);
		float ne = Luminance(ReadColor(uv + stepUV * float2(1, -1)).rgb);
		float sw = Luminance(ReadColor(uv + stepUV * float2(-1, 1)).rgb);
		float se = Luminance(ReadColor(uv + stepUV).rgb);
		float lo = min(Luminance(center.rgb), min(min(nw, ne), min(sw, se)));
		float hi = max(Luminance(center.rgb), max(max(nw, ne), max(sw, se)));
		if (hi - lo < max(0.03125, hi * 0.125))
		{
			return center;
		}
		float2 direction = float2(sw + se - nw - ne, nw + sw - ne - se);
		float reduce = max((nw + ne + sw + se) / 32, 0.0078125);
		float scale = min(abs(direction.x), abs(direction.y)) + reduce;
		direction = clamp(direction / scale, -8, 8) * stepUV;
		float4 nearColor = 0.5 * (ReadColor(uv - direction / 6) + ReadColor(uv + direction / 6));
		float4 farColor = 0.5 * nearColor + 0.25 * (ReadColor(uv - direction / 2) + ReadColor(uv + direction / 2));
		float luma = Luminance(farColor.rgb);
		return luma < lo || luma > hi ? nearColor : farColor;
	}

	float4 frag(Varyings input, out float depth : SV_Depth) : SV_Target
	{
		float2 radial = input.uv * 2 - 1;
		float2 lensUV = input.uv;
		if (optics.z != 0)
			lensUV = saturate(input.uv + radial * dot(radial, radial) * optics.z * .08);
		// Copy the same source texel as the color resolve for full-resolution world UI.
		depth = sceneDepth.SampleLevel(sampler_sceneDepth, lensUV, 0);
		// The display pass receives an already warped and graded image. Only the
		// original depth needs the lens transform again.
		if (effects.w > 1.5) return FilterEdge(input.uv, ReadColor(input.uv));
		// FXAA taps need bilinear filtering. During point presentation all output
		// pixels belonging to a logical cell must still evaluate the same filter.
		float2 uv = lensUV;
		if (balance.w == 0 && (effects.w > .5 || grade.x > 0))
			uv = (floor(uv * texel.zw) + .5) * texel.xy;
		float4 pixel = LensColor(uv);
		if (effects.w > .5) pixel = FilterEdge(uv, pixel);
		if (optics.x > 0 || optics.y > 0) pixel.rgb = BlurLens(uv, pixel, depth);
		if (grade.x > 0) pixel.rgb += grade.x * bloomImage.SampleLevel(sampler_bloomImage, uv, 0).rgb;
		float stops = effects.x;
		if (finish.z > 0) stops += metering.Load(int3(0, 0, 0));
		// Grade straight color. Applying a tone curve or contrast offset directly
		// to premultiplied values contaminates edges and even empty overlays.
		float coverage = balance.z > .5 ? saturate(pixel.a) : 1;
		float3 straight = coverage > 1e-5 ? pixel.rgb / coverage : 0;
		if (blackPoint.w > 0) stops += LocalStops(uv, straight, stops);
		float3 gain = exp2(float3(balance.x + balance.y * .25, -balance.y * .5, -balance.x + balance.y * .25));
		gain /= max(.001, Luminance(gain));
		float3 c = max(straight * gain * exp2(stops), 0);
		if (effects.y > 0.5)
		{
			c = saturate((c * (2.51 * c + 0.03)) / (c * (2.43 * c + 0.59) + 0.14));
		}
		c = lerp(Luminance(c).xxx, c, grade.z);
		c = max(0, (c - .18) * grade.w + .18);
		if (any(blackPoint.rgb != 0) || any(midPoint.rgb != 1) || any(whitePoint.rgb != 1))
			c = pow(max(0, c * whitePoint.rgb + blackPoint.rgb * (1 - saturate(c))), midPoint.rgb);
		if (midPoint.w > 1) c = ApplyTable(c);
		if (film.x > 0)
		{
			float2 p = input.position.xy + film.y * float2(19, 47);
			float noise = frac(52.982 * frac(dot(p, float2(.06711056, .00583715)))) - .5;
			c = max(0, c + noise * film.x * .12 * sqrt(saturate(Luminance(c))));
		}
		float2 offset = (input.uv - crop.xy) / crop.zw * 2 - 1;
		c *= 1 - finish.x * smoothstep(.15, 2, dot(offset, offset));
		if (finish.y > 0)
		{
			if (finish.w >= -1) c = Ink(lensUV, c, depth);
			else c = lerp(c, ink.rgb, finish.y * Outline(lensUV));
		}
		if (paletteInfo.x > 0 || effects.z >= 2)
		{
			c = Quantize(c, input.uv);
		}
		// Additive particles may contribute radiance at zero coverage.
		if (coverage <= 1e-5) c = pixel.rgb * exp2(stops);
		else c *= coverage;
		return float4(c, pixel.a);
	}
	ENDHLSL
}
)";

	// Replaces a material or shader that is missing or does not compile.
	inline const std::string error = R"(Shader "Lightsteam/Error"
{
	HLSLPROGRAM
	#pragma vertex vert
	#pragma fragment frag
	#include "Lightsteam.hlsl"

	float4 vert(float3 position : POSITION) : SV_POSITION
	{
		return ObjectToClipPos(position);
	}

	float4 frag() : SV_Target
	{
		return float4(1, 0, 1, 1);
	}
	ENDHLSL
}
)";

	inline const std::string grid = R"(Shader "Lightsteam/Grid"
{
	HLSLPROGRAM
	#pragma vertex vert
	#pragma fragment frag
	#include "Lightsteam.hlsl"

	float4 gridOrigin, gridU, gridV, gridStyle, colorU, colorV;

	struct GridPoint
	{
		float4 position : SV_Position;
		float2 coordinates : TEXCOORD0;
	};

	GridPoint vert(float3 position : POSITION)
	{
		GridPoint gridPoint;
		gridPoint.coordinates = position.xy * gridOrigin.w + float2(gridU.w, gridV.w);
		float3 world = gridOrigin.xyz + gridU.xyz * gridPoint.coordinates.x + gridV.xyz * gridPoint.coordinates.y;
		gridPoint.position = WorldToClipPos(world);
		return gridPoint;
	}

	float Coverage(float2 position, float2 footprint, float spacing)
	{
		float2 distance = abs(frac(position / spacing + 0.5) - 0.5) * spacing;
		float2 lines = saturate(1 - distance / footprint);
		return max(lines.x, lines.y);
	}

	float4 frag(GridPoint gridPoint) : SV_Target
	{
		float2 p = gridPoint.coordinates;
		float2 width = max(fwidth(p), 0.00001);
		float pixels = max(width.x, width.y);
		float level = max(0, log10(10 * pixels / gridStyle.x));
		float stepSize = gridStyle.x * pow(10, floor(level));
		float minor = Coverage(p, width, stepSize);
		float major = Coverage(p, width, stepSize * 10);
		float coarse = Coverage(p, width, stepSize * 100);
		float strength = lerp(0.42 * minor + 0.58 * major, 0.42 * major + 0.58 * coarse, frac(level));
		float2 axis = saturate(1.5 - abs(p) / width);
		float3 color = lerp(float3(0.045, 0.053, 0.065), colorU.rgb, axis.y);
		color = lerp(color, colorV.rgb, axis.x);
		float fade = 1 - smoothstep(0.08, 0.52, length(p - float2(gridU.w, gridV.w)) / gridStyle.z);
		return float4(color, gridStyle.y * fade * max(strength, max(axis.x, axis.y)));
	}
	ENDHLSL
}
)";

	inline const std::string selection = R"(Shader "Lightsteam/Selection"
{
	HLSLPROGRAM
	#pragma vertex vert
	#pragma fragment frag
	#include "Lightsteam.hlsl"

	float primary;

	float4 vert(float3 position : POSITION, float3 normal : NORMAL, out float3 normalWS : TEXCOORD0) : SV_Position
	{
		normalWS = mul(normal, (float3x3)LS_WorldToObject);
		return ObjectToClipPos(position);
	}

	float4 frag(float4 position : SV_Position, float3 normalWS : TEXCOORD0) : SV_Target
	{
		if (LS_Style.z > 0) return LS_InkMask(normalWS);
		return LS_SelectionMask(position.z, primary);
	}
	ENDHLSL
}
)";

	inline const std::string outline = R"(Shader "Lightsteam/Outline"
{
	HLSLPROGRAM
	#pragma vertex vert
	#pragma fragment frag

	Texture2D selectionMask;
	float outlineOpacity;
	float4 vert(float3 position : POSITION) : SV_Position
	{
		return float4(position, 1);
	}

	float4 frag(float4 position : SV_Position, out float depth : SV_Depth) : SV_Target
	{
		int2 p = int2(position.xy);
		float4 center = selectionMask.Load(int3(p, 0));
		float id = center.r - center.g;
		if (abs(id) < 0.5) discard;
		float edge = 0;
		const int2 offsets[4] = {int2(-2, 0), int2(2, 0), int2(0, -2), int2(0, 2)};
		for (int i = 0; i < 4; ++i)
		{
			float2 adjacent = selectionMask.Load(int3(p + offsets[i], 0)).rg;
			edge = max(edge, abs(id - (adjacent.x - adjacent.y)));
		}
		if (edge < 0.5) discard;
		depth = saturate(center.a + center.b / 255 - 0.000025);
		float3 tint = id > 0 ? float3(1, 0.32, 0.018) : float3(0.04, 0.33, 1);
		return float4(tint, outlineOpacity);
	}
	ENDHLSL
}
)";

	// A camera with identity rotation looks toward the front face along -Z.
	inline const std::string skybox = R"(Shader "Lightsteam/Skybox"
{
	Cull Off
	HLSLPROGRAM
	#pragma vertex vert
	#pragma fragment frag

)" + atmosphere + R"(
	float4 across, vertical, forwardRay, skyTint, skyParams, sunRay, sunColor, atmosphereParams;
	float4 skyOrigin, cloudLayer;
	Texture2D panorama, frontFace, backFace, leftFace, rightFace, topFace, bottomFace;
	SamplerState sampler_panorama, sampler_frontFace, sampler_backFace, sampler_leftFace;
	SamplerState sampler_rightFace, sampler_topFace, sampler_bottomFace;

	struct SkyVertex
	{
		float4 position : SV_POSITION;
		float3 ray : TEXCOORD0;
	};

	SkyVertex vert(float3 position : POSITION)
	{
		SkyVertex result;
		result.position = float4(position.xy, 0, 1);
		result.ray = forwardRay.xyz + position.x * across.xyz + position.y * vertical.xyz;
		return result;
	}

	float4 frag(SkyVertex input) : SV_Target
	{
		float3 d = normalize(input.ray);
		d.z = -d.z;
		d.xz = float2(dot(d.xz, skyParams.xy), dot(d.xz, float2(-skyParams.y, skyParams.x)));
		float3 a = abs(d);
		float3 rgb;
		if (skyParams.z == 0)
		{
			float2 uv = float2(atan2(d.x, d.z) / 6.2831853, asin(clamp(d.y, -1, 1)) / 3.14159265) + .5;
			rgb = panorama.SampleLevel(sampler_panorama, uv, 0).rgb;
		}
		else if (a.z >= max(a.x, a.y))
		{
			float2 uv = float2(d.x * sign(d.z), d.y) * (.5 / a.z) + .5;
			rgb = d.z >= 0 ? frontFace.SampleLevel(sampler_frontFace, uv, 0).rgb : backFace.SampleLevel(sampler_backFace, uv, 0).rgb;
		}
		else if (a.x >= a.y)
		{
			float2 uv = float2(-d.z * sign(d.x), d.y) * (.5 / a.x) + .5;
			rgb = d.x >= 0 ? rightFace.SampleLevel(sampler_rightFace, uv, 0).rgb : leftFace.SampleLevel(sampler_leftFace, uv, 0).rgb;
		}
		else
		{
			float2 uv = float2(d.x, -d.z * sign(d.y)) * (.5 / a.y) + .5;
			rgb = d.y >= 0 ? topFace.SampleLevel(sampler_topFace, uv, 0).rgb : bottomFace.SampleLevel(sampler_bottomFace, uv, 0).rgb;
		}
		float cloudTransmission = 1;
		if (any(atmosphereParams.xy > 0))
			rgb = LS_SkyRadiance(rgb, normalize(input.ray), sunRay.xyz, sunColor.rgb, atmosphereParams, 0,
				skyOrigin.xyz, cloudLayer, cloudTransmission);
		if (sunRay.w > 0)
		{
			float cosine = saturate(dot(normalize(input.ray), sunRay.xyz));
			float width = max(fwidth(cosine), 1e-6);
			float disk = smoothstep(.99995 - width, .99995 + width, cosine);
			float visible = 1;
			if (atmosphereParams.x > 0) visible = smoothstep(-.02, .02, sunRay.y);
			visible *= cloudTransmission;
			rgb += sunColor.rgb * visible * (disk * 7 + .45 * pow(cosine, 450) + .08 * pow(cosine, 22));
		}
		return float4(min(rgb * skyTint.rgb, 65504), 1);
	}
	ENDHLSL
}
)";

	// Normals and bounding boxes in the Scene view.
	inline const std::string debug = R"(Shader "Lightsteam/Debug"
{
	HLSLPROGRAM
	#pragma vertex vert
	#pragma fragment frag
	#include "Lightsteam.hlsl"

	float4 vert(float3 position : POSITION) : SV_POSITION
	{
		return ObjectToClipPos(position);
	}

	float4 lineColor;
	float4 frag() : SV_Target
	{
		return lineColor;
	}
	ENDHLSL
}
)";

	// Vertices arrive in clip space. The normal holds w, alpha and the packed sRGB color.
	// A negative alpha marks distance field text.
	inline const std::string ui = R"(Shader "Lightsteam/UI"
{
	Cull Off
	ZWrite Off
	HLSLPROGRAM
	#pragma vertex vert
	#pragma fragment frag
	Texture2D atlas;
	SamplerState sampler_atlas;
	struct Input
	{
		float3 position : POSITION;
		float3 data : NORMAL;
		float2 uv : TEXCOORD0;
	};
	struct Output
	{
		float4 position : SV_POSITION;
		float4 color : COLOR0;
		float2 uv : TEXCOORD0;
		float sdf : TEXCOORD1;
	};
	Output vert(Input v)
	{
		Output o;
		o.position = float4(v.position, v.data.x);
		uint rgb = uint(v.data.z);
		float3 c = float3(rgb >> 16, (rgb >> 8) & 255, rgb & 255) / 255.0;
		o.color = float4(lerp(c / 12.92, pow((c + 0.055) / 1.055, 2.4), step(0.04045, c)), abs(v.data.y));
		o.sdf = v.data.y < 0 ? 1 : 0;
		o.uv = v.uv;
		return o;
	}
	float4 frag(Output i) : SV_Target
	{
		float4 sampleColor = atlas.Sample(sampler_atlas, i.uv);
		float edge = max(fwidth(sampleColor.a), 0.003);
		if (i.sdf > 0.5)
			sampleColor.a = smoothstep(0.5 - edge, 0.5 + edge, sampleColor.a);
		return i.color * sampleColor;
	}
	ENDHLSL
})";

	// Lines arrive in clip space with their color in the normal. The first texture
	// coordinate holds alpha and the second holds w. Gizmo colors are sRGB.
	inline const std::string gizmos = R"(Shader "Lightsteam/Gizmos"
{
	Cull Off
	ZWrite Off

	HLSLPROGRAM
	#pragma vertex vert
	#pragma fragment frag

	float useMesh;
	float4 meshColor;
	float4x4 clipTransform;

	struct Attributes
	{
		float3 position : POSITION;
		float3 color : NORMAL;
		float2 alphaW : TEXCOORD0;
	};

	struct Varyings
	{
		float4 position : SV_POSITION;
		float4 color : COLOR0;
	};

	float3 ToLinear(float3 color)
	{
		return lerp(color / 12.92, pow(max((color + 0.055) / 1.055, 0), 2.4), step(0.04045, color));
	}

	Varyings vert(Attributes input)
	{
		Varyings output;
		if (useMesh > 0.5)
		{
			output.position = mul(clipTransform, float4(input.position, 1));
			output.color = meshColor;
		}
		else
		{
			output.position = float4(input.position, input.alphaW.y);
			output.color = float4(input.color, input.alphaW.x);
		}
		output.color.rgb = ToLinear(output.color.rgb);
		// Gizmo clipping works with a depth range from -w to w.
		output.position.z = (output.position.z + output.position.w) * 0.5;
		return output;
	}

	float4 frag(Varyings input) : SV_Target
	{
		return input.color;
	}
	ENDHLSL
}
)";

	inline const std::string newShaderTextFile = R"(Shader "Custom/NewShader"
{
	Properties
	{
		tint ("Tint", Color) = (1, 1, 1, 1)
		albedo ("Albedo", 2D) = "white"
	}

	HLSLPROGRAM
	#pragma vertex vert
	#pragma fragment frag
	#pragma lighting
	#include "Lightsteam.hlsl"

	float4 tint;
	Texture2D albedo;
	SamplerState sampler_albedo;

	struct Attributes
	{
		float3 position : POSITION;
		float3 normal : NORMAL;
		float2 uv : TEXCOORD0;
		float2 uv1 : TEXCOORD1;
	};

	struct Varyings
	{
		float4 position : SV_POSITION;
		float2 uv : TEXCOORD0;
		float3 normal : TEXCOORD1;
		float3 world : TEXCOORD2;
		float2 lightmapUV : TEXCOORD3;
	};

	Varyings vert(Attributes input, uint vertexID : SV_VertexID)
	{
		Varyings output;
		output.world = ObjectToWorldPos(input.position);
		output.position = WorldToClipPos(output.world);
		output.normal = ObjectToWorldNormal(input.normal);
		output.uv = input.uv;
		output.lightmapUV = GetLightmapUV(input.uv, input.uv1, vertexID);
		return output;
	}

	float4 frag(Varyings input) : SV_Target
	{
		float4 surface = albedo.Sample(sampler_albedo, input.uv) * tint;
		LightingContext context = GetLightingContext(input.world, input.normal, input.position.xy);
		context.lightmapUV = input.lightmapUV;
		surface.rgb *= ShadeLambert(context);
		surface.rgb = ApplySurfaceFog(surface.rgb, context, surface.a);
		if (LS_FogBlend != 5) surface.rgb = LS_EncodeRadiance(surface.rgb);
		return surface;
	}
	ENDHLSL
}
)";
}
