#ifndef LIGHTSTEAM_SCREEN_INCLUDED
#define LIGHTSTEAM_SCREEN_INCLUDED

#include "ShaderLibrary/Frame.hlsl"

float2 GetScreenUV(float2 pixelPosition)
{
	return (pixelPosition - LS_Raster.xy) / max(LS_Raster.zw, 1.0);
}

// Inputs are completed images supplied by the pass or the material.
float4 SampleSceneColor(Texture2D<float4> image, SamplerState imageSampler, float2 uv)
{
	return image.SampleLevel(imageSampler, uv, 0);
}

float SampleSceneDepth(Texture2D<float> image, SamplerState imageSampler, float2 uv)
{
	return image.SampleLevel(imageSampler, uv, 0);
}

float3 SampleSceneNormal(Texture2D<float4> image, SamplerState imageSampler, float2 uv)
{
	return LS_Unit(image.SampleLevel(imageSampler, uv, 0).rgb * 2 - 1);
}

int2 GetLogicalPixel(float2 pixelPosition)
{
	return int2(floor(pixelPosition - LS_Raster.xy));
}

float LinearEyeDepth(float depth)
{
	return abs((LS_MATRIX_P[2][3] - depth * LS_MATRIX_P[3][3]) /
		(depth * LS_MATRIX_P[3][2] - LS_MATRIX_P[2][2]));
}

float3 LS_ViewPosition(float2 uv, float depth)
{
	// Solve xy = origin + slope * z. The z terms include subpixel jitter,
	// and a mirror's oblique depth plane also depends on x and y.
	float2 ndc = uv * 2 - 1;
	float2 scale = rcp(float2(LS_MATRIX_P[0][0], LS_MATRIX_P[1][1]));
	float2 origin = (ndc * LS_MATRIX_P[3][3] - float2(LS_MATRIX_P[0][3], LS_MATRIX_P[1][3])) * scale;
	float2 slope = (ndc * LS_MATRIX_P[3][2] - float2(LS_MATRIX_P[0][2], LS_MATRIX_P[1][2])) * scale;
	float4 plane = LS_MATRIX_P[2] - depth * LS_MATRIX_P[3];
	float denominator = dot(plane.xy, slope) + plane.z;
	float z = -(dot(plane.xy, origin) + plane.w) /
		(abs(denominator) < 1e-8 ? (denominator < 0 ? -1e-8 : 1e-8) : denominator);
	return float3(origin + slope * z, z);
}

float LinearEyeDepth(float depth, float2 uv)
{
	return abs(LS_ViewPosition(uv, depth).z);
}

float3 ReconstructWorldPosition(float2 uv, float depth)
{
	return _WorldSpaceCameraPos + mul(LS_ViewPosition(uv, depth), (float3x3)LS_MATRIX_V);
}

// Completed opaque inputs are scoped to this view. The optional prepass is
// independent, so an opaque shader never samples the attachment it writes.
bool HasSceneColor()
{
	return LS_SceneInputs.x > 0;
}

bool HasSceneDepth()
{
	return LS_SceneInputs.y > 0;
}

float4 SampleSceneColor(float2 uv)
{
	if (!HasSceneColor()) return 0;
	float4 color = LS_OpaqueColor.SampleLevel(LS_ShadowSampler, saturate(uv), 0);
	color.rgb /= LS_PreExposure();
	return color;
}

float SampleSceneDepth(float2 uv)
{
	if (!HasSceneDepth()) return 1;
	return LS_OpaqueDepth.SampleLevel(LS_ShadowSampler, saturate(uv), 0);
}

float SoftIntersection(float4 position, float distance)
{
	if (!HasSceneDepth() || distance <= 0) return 1;
	float2 uv = GetScreenUV(position.xy);
	float depth = SampleSceneDepth(uv);
	if (depth >= 1) return 1;
	return saturate((LinearEyeDepth(depth, uv) - LinearEyeDepth(position.z, uv)) / distance);
}

#endif
