#ifndef LIGHTSTEAM_ATMOSPHERE_INCLUDED
#define LIGHTSTEAM_ATMOSPHERE_INCLUDED

#include "ShaderLibrary/CloudTransmission.hlsli"


float2 LS_CloudInterval(float3 eye, float3 ray, float4 layer, float distance)
{
	float limit = min(30000, distance);
	if (abs(ray.y) < 1e-7)
	{
		if (eye.y <= layer.x || eye.y >= layer.x + layer.y) return 0;
		return float2(0, limit);
	}
	float2 bounds = (layer.x + float2(0, layer.y) - eye.y) / ray.y;
	return float2(max(0, min(bounds.x, bounds.y)), min(limit, max(bounds.x, bounds.y)));
}

// The haze around the sun in the built-in sky. A wider blur keeps the same energy
// for rough reflections. At 1 it matches the light on a diffuse surface.
// Keep in sync with SceneLighting::SunGlow, which bakes the same light.
float3 LS_SunGlow(float3 ray, float3 sun, float3 energy, float blur)
{
	float spread = blur * blur;
	float sharpness = 20 / (1 + 19 * spread * spread);
	float glow = .038 * (sharpness + 1) * pow(saturate(dot(ray, sun)), sharpness);
	float horizon = lerp(smoothstep(-.02, .02, ray.y), 1, blur);
	return energy * (glow * horizon * smoothstep(-.1, .1, sun.y));
}

// RGB is the radiance along the segment, alpha is the remaining transmittance.
float4 LS_VolumetricClouds(float3 background, float3 eye, float3 ray, float3 sun, float3 light,
	float4 sky, float4 layer, float blur, float2 interval)
{
	if (dot(sun, sun) < .5)
	{
		sun = normalize(float3(.28, .74, .41));
		light = 1;
	}
	float transmission = 1;
	int steps = blur > .35 ? 4 : 12;
	float stepSize = (interval.y - interval.x) / steps;
	float3 radiance = 0;
	float phase = .42 + .4 * saturate(sun.y) + .5 * pow(saturate(dot(ray, sun)), 16);
	[loop] for (int i = 0; i < steps; ++i)
	{
		float3 p = eye + ray * (interval.x + (i + .5) * stepSize);
		float density = LS_CloudDensity(p, sky, layer, blur);
		if (density <= 0) continue;
		float shade = LS_CloudTransmission(p, sun, sky, layer);
		float scatter = 1 - exp(-.054 * density * stepSize);
		radiance += transmission * scatter * (background * .18 + light * (.13 + phase * shade));
		transmission *= 1 - scatter;
		if (transmission < .005) break;
	}
	return float4(radiance, transmission);
}

float3 LS_SkyRadiance(float3 base, float3 ray, float3 sun, float3 energy, float4 sky, float blur,
	float3 eye, float4 layer, out float cloudTransmission)
{
	cloudTransmission = 1;
	float3 rgb = base;
	float3 light = energy;
	if (dot(sun, sun) < .5)
	{
		sun = normalize(float3(.28, .74, .41));
		light = 1;
	}
	float cosine = clamp(dot(ray, sun), -1, 1);
	float daylight = smoothstep(-.14, .06, sun.y);
	if (sky.x > 0)
	{
		// Integrate single scattering and sum the higher, nearly isotropic
		// orders as a geometric series with a bounded hemispherical escape term.
		float3 molecular = float3(.052, .121, .296);
		float aerosol = .022 * sky.x;
		float3 extinction = molecular + aerosol;
		float airMass = rsqrt(.003 + pow(saturate(ray.y), 2));
		float g = .78 * (1 - .84 * blur);
		float phase = (1 - g * g) * pow(max(.01, 1 + g * g - 2 * g * cosine), -1.5);
		float3 scatter = molecular * (.75 * (1 + cosine * cosine)) + aerosol * phase;
		float3 interaction = 1 - exp(-extinction * airMass);
		float3 albedo = (molecular + .88 * aerosol) / extinction;
		float3 retained = .5 * albedo * (1 - exp(-2 * extinction));
		float3 multiple = albedo * retained / (1 - retained);
		float3 air = light * interaction * (scatter / extinction + multiple);
		float3 ground = light * (.08 * saturate(sun.y) + .04);
		rgb = lerp(ground, air, smoothstep(-.13, .02, ray.y)) + float3(.001, .002, .005);
	}
	if (sky.y > 0 && layer.y > 0)
	{
		float2 interval = LS_CloudInterval(eye, ray, layer, 30000);
		if (interval.y > interval.x)
		{
			float4 cloud = LS_VolumetricClouds(rgb, eye, ray, sun, light, sky, layer, blur, interval);
			cloudTransmission = cloud.a;
			rgb = cloud.rgb + cloud.a * rgb;
		}
	}
	else if (sky.y > 0 && ray.y > .01)
	{
		float3 hit = eye + ray * (max(0, layer.x - eye.y) / ray.y);
		float mask = LS_CloudMask(normalize(hit), sky, blur);
		cloudTransmission = 1 - mask;
		float3 inscatter = light * (.42 + .37 * daylight + .42 * pow(saturate(cosine), 16));
		rgb = lerp(rgb, rgb * .19 + inscatter * (1 - .24 * mask), mask);
	}
	return rgb;
}

#endif
