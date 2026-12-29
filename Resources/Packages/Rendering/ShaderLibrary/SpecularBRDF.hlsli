#ifndef LIGHTSTEAM_SPECULAR_BRDF_INCLUDED
#define LIGHTSTEAM_SPECULAR_BRDF_INCLUDED

// Shared by Forward+ surfaces and the secondary hit shader. Roughness is perceptual.
float RoughnessToAlpha(float roughness)
{
	float r = clamp(roughness, 0.045, 1);
	return r * r;
}

float DielectricF0(float ior)
{
	float eta = max(ior, 1);
	float r = (eta - 1) / (eta + 1);
	return r * r;
}

float3 FresnelSchlick(float3 f0, float viewHalf)
{
	float grazing = 1 - saturate(viewHalf);
	float squared = grazing * grazing;
	return lerp(f0, 1.0.xxx, squared * squared * grazing);
}

// GGX distribution times height-correlated Smith visibility. The caller applies
// the incident cosine and Fresnel, including any finite area light adjustment.
float LS_GGX(float nv, float nl, float nh, float alpha)
{
	float a2 = alpha * alpha;
	float nh2 = nh * nh;
	float denominator = (1 - nh2) + nh2 * a2;
	float distribution = a2 / max(3.14159265 * denominator * denominator, 1e-12);
	float viewMask = nl * sqrt(nv * nv * (1 - a2) + a2);
	float lightMask = nv * sqrt(nl * nl * (1 - a2) + a2);
	return distribution * 0.5 / max(viewMask + lightMask, 1e-6);
}

float3 EvaluateSpecularBRDF(float3 normalWS, float3 viewWS, float3 lightWS, float3 f0, float roughness)
{
	float nv = dot(normalWS, viewWS);
	float nl = dot(normalWS, lightWS);
	if (nv <= 0 || nl <= 0) return 0;
	float3 h = normalize(viewWS + lightWS);
	float nh = saturate(dot(normalWS, h));
	return LS_GGX(nv, nl, nh, RoughnessToAlpha(roughness)) * FresnelSchlick(saturate(f0), dot(viewWS, h));
}

#endif
