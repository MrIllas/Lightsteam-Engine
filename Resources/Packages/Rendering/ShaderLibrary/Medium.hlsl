#ifndef LIGHTSTEAM_MEDIUM_INCLUDED
#define LIGHTSTEAM_MEDIUM_INCLUDED

#include "ShaderLibrary/Lighting.hlsl"

float3 ApplyFog(float3 color, float3 fogColor, float eyeDepth, float density)
{
	float transmission = exp(-max(eyeDepth, 0) * max(density, 0));
	return lerp(fogColor, color, transmission);
}

float3 ApplyHeightFog(float3 color, float3 positionWS, float alpha = 1)
{
	if (LS_Fog.x <= 0) return color;
	float3 ray = positionWS - _WorldSpaceCameraPos;
	float lengthInFog = length(ray);
	float startHeight = _WorldSpaceCameraPos.y;
	if (LS_Style.y > .5)
	{
		lengthInFog = abs(dot(ray, LS_MATRIX_V[2].xyz));
		startHeight = positionWS.y + lengthInFog * LS_MATRIX_V[2].y;
	}
	// Integrate exponential density along the ray. Use the denser endpoint
	// to keep the exponential bounded for long descending rays.
	float height = min(startHeight, positionWS.y);
	float falloff = LS_Fog.z;
	float delta = abs(positionWS.y - startHeight) * falloff;
	float factor = delta < .001 ? 1 - delta * .5 : (1 - exp(-delta)) / delta;
	float density = LS_Fog.x * exp(clamp((LS_Fog.y - height) * falloff, -24, 16));
	float3 fog = LS_FogColor.rgb;
	if (LS_FogBlend == 2) fog *= alpha; // Premultiplied
	if (LS_FogBlend == 3 || LS_FogBlend == 4) fog = 0; // Additive
	if (LS_FogBlend == 5) fog = 1; // Multiply
	return ApplyFog(color, fog, lengthInFog, density * factor);
}

float2 LS_PanoramaUV(float3 direction, float2 rotation, float lod, float height)
{
	// Match the skybox's world orientation. Wrap horizontally but keep the
	// vertical filter footprint inside the panorama at either pole.
	float3 d = direction;
	d.z = -d.z;
	d.xz = float2(dot(d.xz, rotation), dot(d.xz, float2(-rotation.y, rotation.x)));
	float longitude = dot(d.xz, d.xz) > 1e-10 ? atan2(d.x, d.z) : 0;
	float2 uv = float2(longitude / 6.2831853, asin(clamp(d.y, -1, 1)) / 3.14159265) + 0.5;
	float edge = min(0.5, 0.5 * exp2(ceil(lod)) / height);
	uv.y = clamp(uv.y, edge, 1 - edge);
	return uv;
}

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
	// The sky shader handles uncovered pixels. Clip the same cloud march to
	// the visible surface for opaque geometry and each transparent layer.
	[branch] if (!skyPixel && LS_WorldSky.y > 0 && LS_CloudLayer.y > 0 && transmission > .005)
	{
		float2 interval = LS_CloudInterval(startWS, ray, LS_CloudLayer, distance);
		[branch] if (interval.y > interval.x)
		{
			float3 background;
			if (LS_WorldSky.x > 0)
			{
				float unused;
				background = LS_SkyRadiance(0, ray, LS_WorldSun.xyz, sun, float4(LS_WorldSky.x, 0, 0, 0),
					0, startWS, LS_CloudLayer, unused);
			}
			else
			{
				uint width, height;
				LS_Environment.GetDimensions(width, height);
				float2 uv = LS_PanoramaUV(ray, LS_EnvironmentSettings.xy, 0, height);
				background = LS_Environment.SampleLevel(LS_EnvironmentSampler, uv, 0).rgb;
			}
			float4 cloud = LS_VolumetricClouds(background, startWS, ray, LS_WorldSun.xyz, sun,
				LS_WorldSky, LS_CloudLayer, 0, interval);
			radiance += transmission * cloud.rgb * LS_EnvironmentTint.rgb;
			transmission *= cloud.a;
		}
	}
	return float4(radiance, 1 - transmission);
}

float4 LS_SurfaceMedium(LightingContext context)
{
	// Opaque pixels have one depth-resolved pass. Each transparent layer
	// samples only the air between the eye and its own fragment position.
	[branch] if (!LS_ExtendedLighting || LS_FogBlend == 0 || LS_WorldFog.w <= 0) return 0;
	if (LS_WorldFog.x + LS_WorldFog.z + LS_LocalFog[0].centerDensity.w + LS_CloudLayer.w <= 0 &&
		(LS_CloudLayer.y <= 0 || LS_WorldSky.y <= 0)) return 0;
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

#endif
