#pragma once

#include <string>

namespace InEngineShaders
{
	// Shared by the visible sky and the material library. Camera exposure happens
	// only after the sky, specular reflections and diffuse light have been combined.
	inline const std::string atmosphere = R"(
float LS_CloudHash(float2 p)
{
	float3 a = frac(p.xyx * float3(.1031, .11369, .13787));
	a += dot(a, a.yzx + 19.19);
	return frac((a.x + a.y) * a.z);
}

float LS_CloudNoise(float2 p)
{
	float2 q = floor(p);
	float2 t = frac(p);
	t = t * t * (3 - 2 * t);
	return lerp(lerp(LS_CloudHash(q), LS_CloudHash(q + float2(1, 0)), t.x),
		lerp(LS_CloudHash(q + float2(0, 1)), LS_CloudHash(q + 1), t.x), t.y);
}

float LS_CloudMask(float3 ray, float4 sky, float blur)
{
	float s, c;
	sincos(sky.w, s, c);
	float2 p = float2(ray.x * c - ray.z * s, ray.z * c + ray.x * s);
	p = p * 1.65 / max(.06, ray.y + .08) + sky.z * float2(1, .28);
	float density = 0;
	float weight = .53;
	[unroll] for (int octave = 0; octave < 5; ++octave)
	{
		float detail = saturate(1 - blur * (octave + .5));
		density += weight * lerp(.5, LS_CloudNoise(p), detail);
		p = float2(p.x * 1.66 - p.y * 1.18, p.x * 1.18 + p.y * 1.66);
		weight *= .49;
	}
	float cover = smoothstep(.49, .68, density + sky.y - .5);
	return cover * smoothstep(.01, .16, ray.y) * saturate(6 * sky.y);
}

float LS_CloudDensity(float3 p, float4 sky, float4 layer, float blur)
{
	float h = (p.y - layer.x) / max(layer.y, 1);
	float profile = smoothstep(0, .22, h) * (1 - smoothstep(.55, 1, h));
	if (profile <= 0) return 0;
	float s, c;
	sincos(sky.w, s, c);
	float2 uv = float2(p.x * c - p.z * s, p.z * c + p.x * s);
	uv = uv * (1.65 / layer.x) + sky.z * float2(1, .28);
	float cell = LS_CloudNoise(uv + h * float2(.23, .12));
	float wisps = LS_CloudNoise(uv * 2.8 + h * float2(.1, -.62));
	float erosion = LS_CloudNoise(uv * 7.3 + h * float2(1.1, .6));
	float shape = lerp(.55 * cell + .28 * wisps + .17 * erosion, .5, blur * .7);
	return saturate((shape + sky.y - .82) * 3.4) * profile * saturate(6 * sky.y);
}

float LS_CloudTransmission(float3 p, float3 sun, float4 sky, float4 layer)
{
	if (sun.y <= 0 || sky.y <= 0 || p.y >= layer.x + layer.y) return 1;
	float altitude = max(.08, sun.y);
	if (layer.y <= 0)
	{
		float3 hit = p + sun * ((layer.x - p.y) / altitude);
		return 1 - LS_CloudMask(normalize(hit), sky, 0);
	}
	float start = max(layer.x - p.y, 0);
	float span = layer.x + layer.y - (p.y + start);
	float density = 0;
	[loop] for (int i = 0; i < 3; ++i)
	{
		float3 sampleWS = p + sun * ((start + span * ((i + .5) / 3)) / altitude);
		density += LS_CloudDensity(sampleWS, sky, layer, .15);
	}
	return exp(-density * span * .018 / altitude);
}

float3 LS_VolumetricClouds(float3 background, float3 eye, float3 ray, float3 sun, float3 light,
	float4 sky, float4 layer, float blur, out float transmission)
{
	transmission = 1;
	float vertical = abs(ray.y) > .001 ? ray.y : .001;
	float2 bounds = (layer.x + float2(0, layer.y) - eye.y) / vertical;
	float start = max(0, min(bounds.x, bounds.y));
	float end = min(30000, max(bounds.x, bounds.y));
	if (end <= start) return background;
	int steps = blur > .35 ? 4 : 12;
	float stepSize = (end - start) / steps;
	float3 radiance = 0;
	float phase = .42 + .4 * saturate(sun.y) + .5 * pow(saturate(dot(ray, sun)), 16);
	[loop] for (int i = 0; i < steps; ++i)
	{
		float3 p = eye + ray * (start + (i + .5) * stepSize);
		float density = LS_CloudDensity(p, sky, layer, blur);
		if (density <= 0) continue;
		float shade = LS_CloudTransmission(p, sun, sky, layer);
		float scatter = 1 - exp(-.054 * density * stepSize);
		radiance += transmission * scatter * (background * .18 + light * (.13 + phase * shade));
		transmission *= 1 - scatter;
		if (transmission < .005) break;
	}
	return radiance + transmission * background;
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
		rgb = LS_VolumetricClouds(rgb, eye, ray, sun, light, sky, layer, blur, cloudTransmission);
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
)";

	inline const std::string medium = R"(
	// A single comparison per ray step. Never apply the surface normal bias to air.
	float LS_MediumVisibility(float3 sampleWS, uint id, float eye)
	{
		[loop] for (int tile = 0; tile < int(LS_Shadow.x); ++tile)
		{
			float4 settings = LS_ShadowSettings[tile];
			float4 rect = LS_ShadowRect[tile];
			if (uint(settings.x) != id || eye > LS_ShadowControl[tile].y || (rect.w > 0 && eye > rect.w)) continue;
			float4 clip = mul(LS_ShadowVP[tile], float4(sampleWS, 1));
			if (clip.w <= 0) continue;
			float3 p = clip.xyz / clip.w;
			if (any(abs(p.xy) > 1) || p.z < 0 || p.z > 1) continue;
			float2 uv = rect.xy + (.5 + p.xy * .5) * rect.z;
			uv = clamp(uv, rect.xy + LS_Shadow.y * .5, rect.xy + rect.z - LS_Shadow.y * .5);
			float depth = LS_ShadowAtlas.SampleLevel(LS_ShadowSampler, uv, 0);
			return lerp(1, step(p.z - settings.y, depth), settings.z);
		}
		return 1;
	}

	float3 LS_MediumLight(float3 p, float3 ray, float2 pixelPosition, float eye)
	{
		float3 light = 0;
		LightingContext context = GetLightingContext(p, -ray, pixelPosition);
		[loop] for (int l = 0; l < GetLightCount(context); ++l)
		{
			LightsteamLightData local = LS_ReadLight(l, context);
			if (local.position.w <= 0) continue;
			float3 toLight = local.position.xyz - p;
			float squared = max(.04, dot(toLight, toLight));
			float ratio = squared / max(1e-8, local.color.w * local.color.w);
			if (ratio >= 1) continue;
			float fade = 1 - ratio * ratio;
			float3 direction = toLight * rsqrt(squared);
			float cone = saturate(dot(-direction, local.direction.xyz) * local.spot.x + local.spot.y);
			float strength = cone * cone / squared;
			[branch] if (local.spot.z == 3) strength = LS_Rectangle(local, toLight, direction);
			if (local.direction.w >= 0) strength *= LS_MediumVisibility(p, uint(local.spot.w), eye);
			light += local.color.rgb * (.08 * fade * fade * strength);
		}
		return light;
	}

	// Compute the visible interval once. Clipping each step to this interval keeps
	// thin local volumes visible even when the global fog has a long step size.
	float2 LS_FogInterval(LightsteamLocalFog region, float3 origin, float3 invRay, float limit)
	{
		float3 center = region.centerDensity.xyz - origin;
		float3 a = (center - region.extentsFade.xyz) * invRay;
		float3 b = (center + region.extentsFade.xyz) * invRay;
		float3 lo = min(a, b), hi = max(a, b);
		return float2(max(max(lo.x, lo.y), max(lo.z, 0)), min(min(hi.x, hi.y), min(hi.z, limit)));
	}

	float4 IntegrateMedium(float3 endWS, float2 pixelPosition, bool skyPixel)
	{
		if (!LS_ExtendedLighting || LS_WorldFog.w <= 0) return 0;
		float3 delta = endWS - _WorldSpaceCameraPos;
		bool ortho = LS_Style.y > .5;
		float3 ray = ortho ? -LS_MATRIX_V[2].xyz : LS_Unit(delta);
		float distance = max(0, dot(delta, ray));
		float3 startWS = endWS - ray * distance;
		float limit = min(distance, LS_WorldFog.y);
		bool global = LS_WorldFog.x > 0 || LS_WorldFog.z > 0;
		float start = global ? 0 : limit;
		float end = global ? limit : 0;
		float2 intervals[4];
		int regions = 0;
		float3 invRay = lerp(-1, 1, step(0, ray)) / max(abs(ray), 1e-8);
		[loop] for (int j = 0; j < 4; ++j)
		{
			if (LS_LocalFog[j].centerDensity.w <= 0) break;
			float2 bounds = LS_FogInterval(LS_LocalFog[j], startWS, invRay, limit);
			intervals[j] = bounds;
			++regions;
			if (bounds.y <= bounds.x) continue;
			start = min(start, bounds.x);
			end = max(end, bounds.y);
		}
		float stepSize = max(0, end - start) / LS_WorldFog.w;
		float jitter = frac(52.982 * frac(dot(pixelPosition, float2(.06711056, .00583715))));
		float cosine = saturate(dot(ray, LS_WorldSun.xyz));
		float3 sun = LS_WorldRadiance.rgb;
		float3 radiance = 0;
		float transmission = 1;
		float shaftPhase = LS_WorldFog.z * (.04 + .52 * pow(cosine, 12)) * (1 - exp(-.012 * stepSize));
		float skyPhase = .11 + .16 * cosine * cosine;
		int steps = stepSize > 0 ? int(LS_WorldFog.w) : 0;
		[loop] for (int i = 0; i < steps; ++i)
		{
			float t = start + i * stepSize;
			float3 p = startWS + ray * (t + jitter * stepSize);
			float optical = stepSize * LS_WorldFog.x * exp(clamp((LS_Fog.y - p.y) * LS_Fog.z, -16, 5));
			float3 tint = optical * LS_FogColor.rgb;
			float3 weightedPosition = optical * p;
			[loop] for (int j = 0; j < regions; ++j)
			{
				float left = max(t, intervals[j].x);
				float right = min(t + stepSize, intervals[j].y);
				if (left >= right) continue;
				LightsteamLocalFog region = LS_LocalFog[j];
				float3 q = startWS + ray * (.5 * (left + right));
				float3 offset = abs(q - region.centerDensity.xyz) / region.extentsFade.xyz;
				float edge = 1 - max(offset.x, max(offset.y, offset.z));
				float amount = (right - left) * region.centerDensity.w * smoothstep(0, max(.0001, region.extentsFade.w), edge);
				tint += amount * region.color.rgb;
				optical += amount;
				weightedPosition += amount * q;
			}
			if (optical <= 0 && shaftPhase <= 0) continue;
			if (regions > 0 && optical > 0) p = weightedPosition / optical;
			float eye = abs(mul(LS_MATRIX_V, float4(p, 1)).z);
			float visibility = LS_MediumVisibility(p, LS_LightCount.y, eye);
			if (LS_CloudLayer.z > 0)
				visibility *= lerp(1, LS_CloudTransmission(p, LS_WorldSun.xyz, LS_WorldSky, LS_CloudLayer), LS_CloudLayer.z);
			float3 direct = sun * visibility;
			radiance += transmission * direct * shaftPhase;
			if (optical <= 0) continue;
			float scatter = 1 - exp(-optical);
			float3 light = tint / optical * (.22 + skyPhase * direct + LS_MediumLight(p, ray, pixelPosition, eye));
			radiance += transmission * light * scatter;
			transmission *= 1 - scatter;
			if (transmission < .005) break;
		}
		// The sky already includes the entire atmosphere. For geometry integrate
		// the shorter air column behind the near fog without a second march.
		if (!skyPixel && LS_CloudLayer.w > 0 && LS_WorldSky.x > 0)
		{
			float altitude = max(0, min(startWS.y, endWS.y));
			float vertical = abs(endWS.y - startWS.y) / 8000;
			float amount = vertical > .001 ? (1 - exp(-vertical)) / vertical : 1;
			float path = distance * amount * exp(-altitude / 8000);
			float loss = 1 - exp(-path * (.000045 + LS_WorldSky.x * .000032) * LS_CloudLayer.w);
			float opacity;
			float3 air = LS_SkyRadiance(0, ray, LS_WorldSun.xyz, sun, float4(LS_WorldSky.x, 0, 0, 0), .5,
				startWS, LS_CloudLayer, opacity);
			radiance += transmission * loss * air;
			transmission *= 1 - loss;
		}
		return float4(radiance, 1 - transmission);
	}

	float4 LS_SurfaceMedium(LightingContext context)
	{
		// Opaque pixels have one depth-resolved pass. Each transparent layer
		// samples only the air between the eye and its own fragment position.
		[branch] if (!LS_ExtendedLighting || LS_FogBlend == 0 || LS_WorldFog.w <= 0) return 0;
		if (LS_WorldFog.x + LS_WorldFog.z + LS_LocalFog[0].centerDensity.w + LS_CloudLayer.w <= 0) return 0;
		return IntegrateMedium(context.positionWS, context.pixelPosition, false);
	}

	float3 ApplyVolume(float3 color, float alpha, float4 medium)
	{
		if (LS_FogBlend == 2) medium.rgb *= alpha;
		if (LS_FogBlend == 3 || LS_FogBlend == 4) medium.rgb = 0;
		if (LS_FogBlend == 5) medium.rgb = medium.aaa;
		return color * (1 - medium.a) + medium.rgb;
	}

	float3 ApplySurfaceFog(float3 color, LightingContext context, float alpha = 1)
	{
		color = ApplyHeightFog(color, context.positionWS, alpha);
		return ApplyVolume(color, alpha, LS_SurfaceMedium(context));
	}
)";

	inline const std::string volume = R"(Shader "Lightsteam/Volume"
{
	Cull Off
	ZWrite Off
	HLSLPROGRAM
	#pragma vertex vert
	#pragma fragment frag
	#pragma lighting
	#include "Lightsteam.hlsl"

	float4 vert(float3 position : POSITION) : SV_POSITION
	{
		return float4(position.xy, 0, 1);
	}

	float4 frag(float4 position : SV_POSITION) : SV_Target
	{
		float2 uv = GetScreenUV(position.xy);
		float depth = SampleSceneDepth(uv);
		float3 endWS = ReconstructWorldPosition(uv, min(depth, .999999));
		float4 medium = IntegrateMedium(endWS, position.xy, depth >= 1);
		return float4(LS_EncodeRadiance(medium.rgb), medium.a);
	}
	ENDHLSL
}
)";
}
