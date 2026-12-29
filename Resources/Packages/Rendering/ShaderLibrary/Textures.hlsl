#ifndef LIGHTSTEAM_TEXTURES_INCLUDED
#define LIGHTSTEAM_TEXTURES_INCLUDED

#include "ShaderLibrary/Math.hlsl"

float3 LS_SurfaceTangent(float3 normalWS, float3 tangentWS)
{
	float3 t = tangentWS - normalWS * dot(normalWS, tangentWS);
	if (dot(t, t) < 1e-8)
	{
		float3 axis = abs(normalWS.x) < 0.9 ? float3(1, 0, 0) : float3(0, 1, 0);
		t = axis - normalWS * dot(normalWS, axis);
	}
	return LS_Unit(t);
}

float3 UnpackNormal(float4 value, float scale = 1)
{
	// Both neighboring 8-bit codes around 0.5 represent a flat normal. Keep
	// the default bump map exactly neutral even on polished surfaces.
	float2 encoded = value.xy * 255 - 127.5;
	float2 xy = sign(encoded) * max(abs(encoded) - 0.5, 0) * (scale / 127);
	return LS_Unit(float3(xy, sqrt(saturate(1 - dot(xy, xy)))));
}

float3 TangentToWorld(float3 normalTS, float3 normalWS, float4 tangentWS)
{
	float3 tangent = LS_SurfaceTangent(normalWS, tangentWS.xyz);
	float3 bitangent = cross(normalWS, tangent) * (tangentWS.w < 0 ? -1 : 1);
	return LS_Unit(normalTS.x * tangent + normalTS.y * bitangent + normalTS.z * normalWS);
}

float2 TransformUV(float2 uv, float4 scaleOffset, float rotation = 0)
{
	float sine, cosine;
	sincos(rotation, sine, cosine);
	return mul(float2x2(cosine, -sine, sine, cosine), uv * scaleOffset.xy) + scaleOffset.zw;
}

float SampleLightRamp(float amount, float bands)
{
	float intervals = max(round(bands) - 1, 1);
	return round(saturate(amount) * intervals) / intervals;
}

float3 SampleLightRamp(Texture2D ramp, SamplerState samplerRamp, float amount)
{
	uint width, height;
	ramp.GetDimensions(width, height);
	float u = (0.5 + saturate(amount) * (width - 1)) / width;
	return ramp.SampleLevel(samplerRamp, float2(u, 0.5), 0).rgb;
}

float3 SamplePalette(Texture2D palette, SamplerState samplerPalette, float index, float size)
{
	size = max(1, floor(size));
	return palette.SampleLevel(samplerPalette, float2((clamp(floor(index), 0, size - 1) + 0.5) / size, 0.5), 0).rgb;
}

// Reorient a tangent-space detail normal around the base normal.
float3 BlendDetailNormal(float3 base, float3 detail)
{
	float3 t = base + float3(0, 0, 1);
	float3 u = detail * float3(-1, -1, 1);
	return LS_Unit(t * dot(t, u) - u * t.z);
}

float3 FlatNormal(float3 positionWS, float3 reference)
{
	float3 n = SafeNormalize(cross(ddx(positionWS), ddy(positionWS)), reference);
	return dot(n, reference) < 0 ? -n : n;
}

float3 SampleNormalWS(Texture2D normalMap, SamplerState normalSampler, float2 uv,
	float strength, float3 normalWS, float4 tangentWS)
{
	float3 normalTS = UnpackNormal(normalMap.Sample(normalSampler, uv), strength);
	return TangentToWorld(normalTS, normalWS, tangentWS);
}

#endif
