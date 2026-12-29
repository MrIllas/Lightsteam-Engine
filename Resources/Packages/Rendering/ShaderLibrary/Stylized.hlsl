#ifndef LIGHTSTEAM_STYLIZED_INCLUDED
#define LIGHTSTEAM_STYLIZED_INCLUDED

#include "ShaderLibrary/Surface.hlsl"

struct CelSettings
{
	float bands;
	float bandSoftness;
	float3 shadowColor;
	float rim;
	float rimPower;
	float3 rimColor;
	float highlight;
	float highlightSize;
	float3 highlightColor;
};

CelSettings DefaultCelSettings()
{
	CelSettings settings;
	settings.bands = 4;
	settings.bandSoftness = 0.035;
	settings.shadowColor = 0;
	settings.rim = 0.15;
	settings.rimPower = 3;
	settings.rimColor = 1;
	settings.highlight = 0.25;
	settings.highlightSize = 0.03;
	settings.highlightColor = 1;
	return settings;
}

// Filter just the threshold crossed by this pixel. When a footprint spans
// many bands, blend towards the continuous ramp to suppress distant shimmer.
float FilteredLightRamp(float amount, float bands, float softness)
{
	float intervals = max(1, round(bands) - 1);
	float scaled = saturate(amount) * intervals;
	float footprint = fwidth(scaled);
	float width = clamp(max(0.5 * footprint, softness), 0.0001, 0.5);
	float transition = smoothstep(0.5 - width, 0.5 + width, frac(scaled));
	float band = (floor(scaled) + transition) / intervals;
	return lerp(band, saturate(amount), smoothstep(1, 2, footprint));
}

struct CelLighting
{
	float amount;
	float3 direct;
	float3 indirect;
	float3 accents;
};

CelLighting EvaluateCelLighting(LightingContext context, CelSettings settings)
{
	float3 lit = 0;
	float3 available = 0;
	float3 highlights = 0;
	float3 normal = context.normalWS;
	float threshold = 1 - saturate(settings.highlightSize);
	float width = clamp(length(fwidth(normal)) * 0.15, 0.001, 0.08);
	for (int i = 0; i < GetLightCount(context); ++i)
	{
		LightSample light = GetLight(i, context);
		float facing = saturate(dot(normal, light.direction));
		lit += light.color * facing;
		available += GetUnshadowedLightColor(light);
		float3 halfVector = LS_Unit(context.viewWS + light.direction);
		float highlight = smoothstep(threshold - width, threshold + width, dot(normal, halfVector));
		highlights += light.color * (facing * highlight);
	}

	// Quantize one energy-weighted response after the light loop. Every light
	// contributes its true hue without introducing a separate set of bands.
	CelLighting result;
	result.amount = saturate(Luminance(lit) / max(Luminance(available), 1e-6));
	result.direct = lerp(available, lit / max(result.amount, 1e-5), smoothstep(0, 0.05, result.amount));
	result.indirect = GetIndirectDiffuse(context);
	float rim = settings.rim * RimFactor(context, settings.rimPower);
	result.accents = settings.rimColor * rim + settings.highlightColor * settings.highlight * highlights;
	return result;
}

float3 LS_ApplyCel(CelLighting light, float3 albedo, float3 ramp)
{
	return albedo * (light.indirect + light.direct * ramp) + light.accents;
}

float3 ShadeCel(LightingContext context, float3 albedo, CelSettings settings)
{
	CelLighting light = EvaluateCelLighting(context, settings);
	float band = FilteredLightRamp(light.amount, settings.bands, settings.bandSoftness);
	return LS_ApplyCel(light, albedo, lerp(settings.shadowColor, 1.0.xxx, band));
}

float3 ShadeCel(LightingContext context, float3 albedo, CelSettings settings,
	Texture2D ramp, SamplerState rampSampler, bool useRamp)
{
	CelLighting light = EvaluateCelLighting(context, settings);
	float band = FilteredLightRamp(light.amount, settings.bands, settings.bandSoftness);
	float3 tone = lerp(settings.shadowColor, 1.0.xxx, band);
	[branch] if (useRamp) tone = SampleLightRamp(ramp, rampSampler, light.amount);
	return LS_ApplyCel(light, albedo, tone);
}

float3 ShadeBands(LightingContext context, float3 baseColor, float bands, float rim, float highlights)
{
	CelSettings settings = DefaultCelSettings();
	settings.bands = bands;
	settings.rim = rim;
	settings.highlight = highlights;
	return ShadeCel(context, baseColor, settings);
}

// Rotate the camera-space normal into the pixel's local view frame. A sphere
// retains its captured highlight toward the edge of a wide perspective lens.
float2 MatCapUV(LightingContext context)
{
	float3 n = WorldToViewDir(context.normalWS);
	float3 v = WorldToViewDir(context.viewWS);
	float2 projected = n.xy - v.xy * ((dot(v.xy, n.xy) / max(1 + v.z, 1e-5)) + n.z);
	return saturate(projected * 0.5 + 0.5);
}

#endif
