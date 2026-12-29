#ifndef LIGHTSTEAM_LIGHTS_INCLUDED
#define LIGHTSTEAM_LIGHTS_INCLUDED

#include "ShaderLibrary/Core.hlsl"
#include "ShaderLibrary/Atmosphere.hlsl"

float3 GetAmbientLight()
{
	return LS_Ambient.rgb;
}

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

#endif
