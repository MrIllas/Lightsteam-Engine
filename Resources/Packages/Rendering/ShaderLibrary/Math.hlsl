#ifndef LIGHTSTEAM_MATH_INCLUDED
#define LIGHTSTEAM_MATH_INCLUDED

float3 LS_Unit(float3 v)
{
	return v * rsqrt(max(dot(v, v), 1e-12));
}

float OrderedDither(int2 pixel)
{
	uint2 p = uint2(pixel) & 3u;
	uint2 pair = uint2(p.x ^ p.y, p.y);
	uint code = 8 * (pair.x & 1) + 4 * (pair.y & 1) + (pair.x & 2) + (pair.y >> 1);
	return (code + 0.5) / 16.0;
}

float3 SafeNormalize(float3 vectorWS, float3 fallback)
{
	float lengthSq = dot(vectorWS, vectorWS);
	return lengthSq > 1e-12 ? vectorWS * rsqrt(lengthSq) : fallback;
}

float Luminance(float3 linearColor)
{
	return dot(linearColor, float3(0.2126, 0.7152, 0.0722));
}

float3 LinearToSRGB(float3 linearColor)
{
	float3 value = max(0, linearColor);
	return lerp(12.92 * value, 1.055 * pow(value, 1.0 / 2.4) - 0.055, step(0.0031308, value));
}

float3 SRGBToLinear(float3 color)
{
	return lerp(color / 12.92, pow(max(0, (color + 0.055) / 1.055), 2.4), step(0.04045, color));
}

#endif
