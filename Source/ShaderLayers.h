#pragma once
#include <string>

namespace InEngineShaders
{
	inline const std::string layers = R"hlsl(
struct PBRLayers
{
	float4 tangentWS;
	float coat;
	float coatRoughness;
	float3 coatNormalWS;
	float anisotropy;
	float anisotropyRotation;
	float sheen;
	float3 sheenColor;
	float sheenRoughness;
	float subsurface;
	float3 scatterColor;
	float scatterRadius;
	float transmission;
	float ior;
	float thickness;
	float3 attenuationColor;
	float attenuationDistance;
};

PBRLayers DefaultPBRLayers(float4 tangentWS)
{
	PBRLayers layers = (PBRLayers)0;
	layers.tangentWS = tangentWS;
	layers.coatRoughness = 0.12;
	layers.sheenColor = 1;
	layers.sheenRoughness = 0.5;
	layers.scatterColor = float3(1, 0.35, 0.18);
	layers.scatterRadius = .015;
	layers.ior = 1.5;
	layers.thickness = 0.1;
	layers.attenuationColor = 1;
	layers.attenuationDistance = 1;
	return layers;
}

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

// Height is white at the top. Interpolate the first crossing of a bounded ray
// and the sampled relief. Gradients must be taken before the divergent search.
float2 ParallaxUV(Texture2D heightMap, SamplerState heightSampler, float2 uv, float scale, LightingContext context, float4 tangentWS)
{
	float2 dx = ddx(uv);
	float2 dy = ddy(uv);
	float nv = saturate(dot(context.normalWS, context.viewWS));
	float3 t = LS_SurfaceTangent(context.normalWS, tangentWS.xyz);
	float3 b = cross(context.normalWS, t) * (tangentWS.w < 0 ? -1 : 1);
	float2 ray = float2(dot(context.viewWS, t), dot(context.viewWS, b));
	ray *= max(scale, 0) * smoothstep(0, 0.15, nv) / max(nv, 0.15);
	float steps = round(lerp(24, 8, nv));
	float previous = 1 - saturate(heightMap.SampleGrad(heightSampler, uv, dx, dy).r);
	[loop] for (int i = 1; i <= int(steps) && previous > 0; ++i)
	{
		float depth = i / steps;
		float height = heightMap.SampleGrad(heightSampler, uv - depth * ray, dx, dy).r;
		float remaining = 1 - saturate(height) - depth;
		if (remaining <= 0)
		{
			float fraction = previous / max(previous - remaining, 1e-6);
			return uv - ray * ((i - 1 + fraction) / steps);
		}
		previous = remaining;
	}
	return uv;
}

// Central differences span at least a pixel footprint to keep relief stable
// at a distance. Strength is the peak-to-valley height in UV units.
float3 HeightNormal(Texture2D heightMap, SamplerState heightSampler, float2 uv, float strength)
{
	uint width, height;
	heightMap.GetDimensions(width, height);
	float2 dx = ddx(uv);
	float2 dy = ddy(uv);
	float2 span = max(1.0 / float2(width, height), abs(dx) + abs(dy));
	float2 u = float2(span.x, 0);
	float2 v = float2(0, span.y);
	float du = heightMap.SampleGrad(heightSampler, uv - u, dx, dy).r - heightMap.SampleGrad(heightSampler, uv + u, dx, dy).r;
	float dv = heightMap.SampleGrad(heightSampler, uv - v, dx, dy).r - heightMap.SampleGrad(heightSampler, uv + v, dx, dy).r;
	return LS_Unit(float3(float2(du, dv) * (0.5 * strength / span), 1));
}

float3 VolumeTransmittance(float3 attenuationColor, float attenuationDistance, float pathLength)
{
	if (attenuationDistance <= 0 || pathLength <= 0) return 1;
	return pow(clamp(attenuationColor, 1e-6, 1), pathLength / attenuationDistance);
}

float2 LS_SplitSum(float nv, float roughness)
{
	float4 packed = LS_BRDF.SampleLevel(sampler_LS_BRDF, float2(nv, roughness), 0);
	return (packed.rg * 256 + packed.ba) / 257;
}

// A white GGX conductor reflects weights.x + weights.y after one bounce.
// Return the missing energy in proportion to the material's reflectance.
float3 SpecularEnergyCompensation(float3 f0, float2 weights)
{
	return 1 + saturate(f0) * (rcp(clamp(weights.x + weights.y, 0.05, 1)) - 1);
}

float LS_GGX(float nv, float nl, float nh, float alpha)
{
	float a2 = alpha * alpha;
	float denominator = nh * nh * (a2 - 1) + 1;
	float distribution = a2 / max(3.14159265 * denominator * denominator, 1e-12);
	float viewMask = nl * sqrt(nv * nv * (1 - a2) + a2);
	float lightMask = nv * sqrt(nl * nl * (1 - a2) + a2);
	return distribution * 0.5 / max(viewMask + lightMask, 1e-6);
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

// Normalized diffusion profile in world units. The opaque snapshot is complete
// before this receiver replay. Reject taps crossing the receiver's depth range.
float3 LS_DiffuseProfile(LightingContext context, float3 local, PBRLayers layers)
{
	float eye = abs(mul(LS_MATRIX_V, float4(context.positionWS, 1)).z);
	float radius = layers.scatterRadius;
	float projected = radius * abs(LS_MATRIX_P[1][1]) * .5 * LS_Raster.w;
	if (LS_Style.y < .5) projected /= max(eye, .001);
	if (projected < .35) return local;
	float2 center = GetScreenUV(context.pixelPosition);
	float3 mean = local;
	float3 weights = 1;
	float3 attenuation = 1 / max(.05, layers.scatterColor);
	[loop] for (int i = 0; i < 12; ++i)
	{
		float d = (i + .5) / 12;
		float angle = i * 2.39996323;
		float2 uv = center + float2(cos(angle), sin(angle)) * (d * min(projected, 36)) / LS_Raster.zw;
		if (any(uv < 0) || any(uv >= 1)) continue;
		float depth = SampleSceneDepth(uv);
		float delta = abs(LinearEyeDepth(depth, uv) - eye);
		if (depth >= 1 || delta >= radius) continue;
		float3 x = attenuation * (3 * d);
		float3 weight = (exp(-x) + exp(-3 * x)) * (1 - smoothstep(.2, 1, delta / radius));
		mean += SampleSceneColor(uv).rgb * weight;
		weights += weight;
	}
	return lerp(local, mean / weights, saturate(layers.subsurface));
}

float3 LS_ShadePBR(LightingContext context, PBRSurface surface, PBRLayers layers, bool glass, out float3 throughput)
{
	const float pi = 3.14159265;
	float3 n = context.normalWS;
	float3 v = context.viewWS;
	float nv = max(saturate(dot(n, v)), 1e-4);
	float metallic = saturate(surface.metallic);
	float roughness = clamp(surface.roughness, 0.045, 1);
	float alpha = roughness * roughness;
	float ior = max(layers.ior, 1);
	float reflectivity = (ior - 1) / (ior + 1);
	float3 f0 = lerp(reflectivity * reflectivity, surface.albedo, metallic);
	float3 dielectric = surface.albedo * (1 - metallic);
	float3 transmitted = dielectric * saturate(layers.transmission);
	float3 diffuse = dielectric - transmitted;
	float coat = saturate(layers.coat);
	float coatRoughness = clamp(layers.coatRoughness, 0.045, 1);
	float3 coatNormal = n;
	if (coat > 0 && dot(layers.coatNormalWS, layers.coatNormalWS) > .001)
		coatNormal = normalize(layers.coatNormalWS);
	float coatNV = max(saturate(dot(coatNormal, v)), 1e-4);
	float3 sheen = saturate(layers.sheen * layers.sheenColor);
	float sheenRoughness = clamp(layers.sheenRoughness, 0.1, 1);
	float anisotropy = clamp(layers.anisotropy, -1, 1);
	float3 t = 0;
	float3 b = 0;
	float2 axes = alpha;
	LightingContext reflectionContext = context;
	[branch] if (anisotropy != 0)
	{
		float sine, cosine;
		sincos(layers.anisotropyRotation, sine, cosine);
		float signB = layers.tangentWS.w < 0 ? -1 : 1;
		t = LS_SurfaceTangent(n, layers.tangentWS.xyz);
		t = t * cosine + cross(n, t) * (signB * sine);
		b = cross(n, t) * signB;
		float aspect = sqrt(1 - 0.9 * abs(anisotropy));
		axes = max(0.002, alpha * float2(1 / aspect, aspect));
		if (anisotropy < 0) axes = axes.yx;
		float3 grain = anisotropy > 0 ? b : t;
		float3 bent = LS_Unit(v - grain * dot(grain, v));
		reflectionContext.normalWS = LS_Unit(lerp(n, bent, abs(anisotropy) * (1 - roughness)));
	}

	bool hasReflection = LS_Detail.w > 0 || LS_EnvironmentSettings.w > 0 ||
		LS_ProbeCenter[0].w > 0 || LS_ProbeCenter[1].w > 0;
	float2 weights = float2(1, 0);
	[branch] if (hasReflection || glass || GetLightCount(context) > 0)
	{
		weights = LS_SplitSum(nv, roughness);
	}
	float3 compensation = SpecularEnergyCompensation(f0, weights);
	float3 specularWeight = saturate((f0 * weights.x + weights.y) * compensation);
	float3 irradiance = GetUnoccludedIndirectDiffuse(context);
	float3 indirect = irradiance * diffuse;
	throughput = (1 - specularWeight) * transmitted;
	if (hasReflection)
	{
		float4 reflection = LS_Reflection(reflectionContext, roughness);
		indirect = (1 - specularWeight * reflection.a) * indirect + specularWeight * reflection.rgb;
	}
	float3 sheenWeight = 0;
	[branch] if (layers.sheen > 0)
	{
		sheenWeight = sheen * (0.1 + 0.9 * pow(1 - nv, 4));
		indirect = lerp(indirect, irradiance, sheenWeight);
		throughput *= 1 - sheenWeight;
	}
	[branch] if (coat > 0)
	{
		float factor = coat * (0.04 + 0.96 * pow(1 - coatNV, 5));
		if (hasReflection)
		{
			LightingContext coatContext = context;
			coatContext.normalWS = coatNormal;
			float2 coatWeights = LS_SplitSum(coatNV, coatRoughness);
			factor = coat * saturate(0.04 * coatWeights.x + coatWeights.y);
			float4 coatReflection = LS_Reflection(coatContext, coatRoughness);
			indirect = (1 - factor) * indirect + factor * coatReflection.rgb;
		}
		throughput *= 1 - factor;
	}
	// Occlusion maps and SSAO often describe the same corner.
	float3 total = indirect * min(surface.occlusion, GetAmbientOcclusion(context));
	for (int i = 0; i < GetLightCount(context); i++)
	{
		LightSample light = GetLight(i, context);
		float nl = dot(n, light.direction);
		bool thin = !glass && layers.transmission > 0;
		if (light.distanceAttenuation <= 0 || light.coneAttenuation <= 0 ||
			(nl <= 0 && !thin && layers.subsurface <= 0)) continue;
		float3 scatter = saturate(nl);
		[branch] if (layers.subsurface > 0)
		{
			float3 diffusion = SubsurfaceDiffuse(nl, layers.scatterColor, layers.thickness);
			scatter = lerp(scatter, diffusion, saturate(layers.subsurface));
		}
		float3 response = diffuse * scatter / pi;
		[branch] if (nl <= 0 && (thin || layers.subsurface > 0))
		{
			response *= 1 - specularWeight;
			[branch] if (thin)
			{
				float path = layers.thickness / max(-nl, 0.05);
				float3 attenuation = VolumeTransmittance(layers.attenuationColor, layers.attenuationDistance, path);
				response += throughput * attenuation * (-nl / pi);
			}
			total += response * light.color;
			continue;
		}
		float3 h = LS_Unit(v + light.direction);
		float nh = saturate(dot(n, h));
		float vh = saturate(dot(v, h));
		float grazing = pow(1 - vh, 5);
		float3 fresnel = f0 + (1 - f0) * grazing;
		float specular;
		[branch] if (anisotropy != 0)
		{
			specular = LS_AnisotropicGGX(v, light.direction, h, t, b, nv, nl, nh, axes);
		}
		else specular = LS_GGX(nv, nl, nh, alpha);
		specular *= nl;
		[branch] if (LS_ExtendedLighting && light.type == 3)
			specular = LS_RectSpecular(LS_ReadLight(i, context), context.positionWS, reflect(-v, n),
				t, axes, light.solidAngle, specular);
		response = (1 - fresnel) * response + specular * fresnel * compensation;
		[branch] if (layers.sheen > 0)
		{
			response *= 1 - sheenWeight;
			response += sheen * LS_ClothSheen(nv, nl, nh, sheenRoughness) * nl;
		}
		[branch] if (coat > 0)
		{
			float factor = coat * (0.04 + 0.96 * grazing);
			float coatNL = saturate(dot(coatNormal, light.direction));
			float coatNH = saturate(dot(coatNormal, h));
			float coatAlpha = coatRoughness * coatRoughness;
			float coatSpecular = LS_GGX(coatNV, coatNL, coatNH, coatAlpha) * coatNL;
			[branch] if (LS_ExtendedLighting && light.type == 3)
				coatSpecular = LS_RectSpecular(LS_ReadLight(i, context), context.positionWS, reflect(-v, coatNormal),
					0, coatAlpha, light.solidAngle, coatSpecular);
			response = lerp(response, coatSpecular, factor);
		}
		total += response * light.color;
	}
	[branch] if (layers.subsurface > 0 && LS_SceneInputs.w > 0 && HasSceneColor() && HasSceneDepth())
		total = LS_DiffuseProfile(context, total, layers);
	return total + surface.emission;
}

float3 ShadeLayeredPBR(LightingContext context, PBRSurface surface, PBRLayers layers)
{
	float3 throughput;
	return LS_ShadePBR(context, surface, layers, false, throughput);
}

float3 ShadePBR(LightingContext context, PBRSurface surface)
{
	// Constant layers let DXC eliminate every optional lobe and texture.
	return ShadeLayeredPBR(context, surface, DefaultPBRLayers(0));
}

float2 RefractedUV(LightingContext context, float depth, float ior, float thickness, out float pathLength)
{
	float2 uv = GetScreenUV(context.pixelPosition);
	pathLength = 0;
	if (thickness <= 0) return uv;
	float3 direction = refract(-context.viewWS, context.normalWS, 1 / max(ior, 1));
	pathLength = max(thickness, 0) / max(-dot(context.normalWS, direction), 0.05);
	if (ior <= 1 || !HasSceneColor()) return uv;
	float4 exitClip = WorldToClipPos(context.positionWS + direction * pathLength);
	if (exitClip.w <= 1e-5) return uv;
	float2 warped = 0.5 * (exitClip.xy / exitClip.w + 1);
	if (any(warped < 0) || any(warped > 1)) return uv;
	// Avoid pulling foreground objects into the glass from a neighboring pixel.
	if (HasSceneDepth() && SampleSceneDepth(warped) <= depth) return uv;
	return warped;
}

// Use LS_CUSTOM_FOG. The completed opaque image already includes its own fog.
float4 ShadeGlass(LightingContext context, PBRSurface surface, PBRLayers layers, float depth, float coverage)
{
#if LS_PASS == 4
	// Normal captures record the authored coverage even without a scene copy.
	return float4(0, 0, 0, coverage);
#else
	float3 throughput;
	float3 local = LS_ShadePBR(context, surface, layers, true, throughput);
	float4 medium = LS_SurfaceMedium(context);
	float3 fogged = ApplyVolume(ApplyHeightFog(local, context.positionWS), 1, medium);
	[branch] if (layers.transmission <= 0 || surface.metallic >= 1) return float4(fogged, coverage);
	float pathLength;
	float2 uv = RefractedUV(context, depth, layers.ior, layers.thickness, pathLength);
	throughput *= VolumeTransmittance(layers.attenuationColor, layers.attenuationDistance, pathLength);
	float3 inScatter = ApplyVolume(ApplyHeightFog(0, context.positionWS), 1, medium);
	if (HasSceneColor())
	{
		float3 background = SampleSceneColor(uv).rgb;
		return float4(max(0, fogged + throughput * (background - inScatter)), coverage);
	}
	// Views without an opaque copy can still composite the surface by alpha.
	float opacity = max(0.001, 1 - saturate(dot(throughput, float3(0.2126, 0.7152, 0.0722))));
	return float4(max(0, fogged - inScatter) / opacity + inScatter, coverage * opacity);
#endif
}
)hlsl";
}
