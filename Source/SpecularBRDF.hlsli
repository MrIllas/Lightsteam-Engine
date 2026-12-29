// Isotropic GGX with correlated Smith masking, shared by Forward+ and ray hits.
#ifndef LS_BRDF_SOURCE
#define LS_BRDF_SOURCE(body) body
#endif

LS_BRDF_SOURCE(
float LS_GGX(float nv, float nl, float nh, float alpha)
{
	float a2 = alpha * alpha;
	float denominator = nh * nh * (a2 - 1) + 1;
	float distribution = a2 / max(3.14159265 * denominator * denominator, 1e-12);
	float viewMask = nl * sqrt(nv * nv * (1 - a2) + a2);
	float lightMask = nv * sqrt(nl * nl * (1 - a2) + a2);
	return distribution * 0.5 / max(viewMask + lightMask, 1e-6);
}
)

#undef LS_BRDF_SOURCE
