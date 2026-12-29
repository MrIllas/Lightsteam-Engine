#ifndef LIGHTSTEAM_BRDF_INCLUDED
#define LIGHTSTEAM_BRDF_INCLUDED

#include "ShaderLibrary/Math.hlsl"

#include "ShaderLibrary/SpecularBRDF.hlsli"

// Pixel stage only. Broaden narrow GGX highlights over the pixel's normal variation.
float FilterRoughness(float roughness, float3 normalWS)
{
	float3 dx = ddx(normalWS);
	float3 dy = ddy(normalWS);
	float variance = min(0.18, 0.30 * (dot(dx, dx) + dot(dy, dy)));
	float alpha = RoughnessToAlpha(roughness);
	return sqrt(sqrt(saturate(alpha * alpha + variance)));
}

// The shared split-sum lookup is bound only when the shader samples it.
Texture2D<float4> LS_BRDF;
SamplerState sampler_LS_BRDF;

float3 VolumeTransmittance(float3 attenuationColor, float attenuationDistance, float pathLength)
{
	if (attenuationDistance <= 0 || pathLength <= 0) return 1;
	return pow(clamp(attenuationColor, 1e-6, 1), pathLength / attenuationDistance);
}

float2 LS_SplitSum(float nv, float roughness)
{
	// TextureLease integrates the endpoints at texel centers, including r = 1.
	float2 uv = (saturate(float2(nv, roughness)) * 63 + 0.5) / 64;
	float4 packed = LS_BRDF.SampleLevel(sampler_LS_BRDF, uv, 0);
	return (packed.rg * 256 + packed.ba) / 257;
}

// A white GGX conductor reflects weights.x + weights.y after one bounce.
// Return the missing energy in proportion to the material's reflectance.
float3 SpecularEnergyCompensation(float3 f0, float2 weights)
{
	return 1 + saturate(f0) * (rcp(clamp(weights.x + weights.y, 0.05, 1)) - 1);
}

float LS_AnisotropicGGX(float3 v, float3 l, float3 h, float3 t, float3 b, float nv, float nl, float nh, float2 axes)
{
	float2 slope = float2(dot(t, h), dot(b, h)) / axes;
	float denominator = dot(slope, slope) + nh * nh;
	float distribution = rcp(max(3.14159265 * axes.x * axes.y * denominator * denominator, 1e-12));
	float viewMask = nl * length(float3(axes * float2(dot(t, v), dot(b, v)), nv));
	float lightMask = nv * length(float3(axes * float2(dot(t, l), dot(b, l)), nl));
	return distribution * 0.5 / max(viewMask + lightMask, 1e-6);
}

float LS_ClothSheen(float nv, float nl, float nh, float roughness)
{
	// Charlie distribution with the Neubelt visibility approximation.
	float exponent = rcp(max(roughness * roughness, 0.01));
	float distribution = (2 + exponent) * pow(saturate(1 - nh * nh), exponent * 0.5) / 6.2831853;
	return distribution / max(4 * (nl + nv - nl * nv), 1e-5);
}

float3 SubsurfaceDiffuse(float nl, float3 scatterColor, float thickness)
{
	// Normalized directional diffusion. Each wavelength has its own terminator
	// width. Thin regions also transmit diffuse light from the far hemisphere.
	float3 width = saturate(scatterColor);
	float3 wrap = max(nl + width, 0) / ((1 + width) * (1 + width));
	float3 back = exp(-max(thickness, 0) / max(width, 0.001)) * width;
	return lerp(wrap, saturate(-nl), back * 0.5);
}

float SpecularHorizon(float3 reflectionWS, float3 geometricNormalWS)
{
	float horizon = saturate(1 + 1.3 * dot(reflectionWS, geometricNormalWS));
	return horizon * horizon;
}

#endif
