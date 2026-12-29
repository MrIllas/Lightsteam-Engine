float4 LS_Motion(float4 currentClip, float4 previousClip)
{
	if (previousClip.w <= 1e-6 || currentClip.w <= 1e-6) return 0;
	float3 previous = previousClip.xyz / previousClip.w;
	float2 motion = 0.5 * (currentClip.xy / currentClip.w - previous.xy);
	if (previous.z < 0 || previous.z > 1 || any(abs(motion) >= 1)) return 0;
	// Blended objects also show the background. Reduce their history weight.
	return float4(motion, 1 - previous.z, LS_ObjectSettings.w < 0 ? .5 : 1);
}

float4 LS_SurfaceOutput(LightingContext context, float4 position, float4 surface)
{
#if LS_PASS == 5
	// Particle motion masks invalidate history only where the fragment survived clip.
	if (LS_ObjectSettings.y == 0 && LS_ObjectSettings.x < 0) return 0;
	// Billboards use zero identity and carry their soft edge distance in z.
	if (LS_ObjectSettings.y == 0 && LS_ObjectSettings.z > 0)
		surface.a *= SoftIntersection(position, LS_ObjectSettings.z);
#endif
	if (LS_Occlusion.w > 0) surface.rgb = LS_DebugSurface(context, position.z);
#ifndef LS_CUSTOM_FOG
	else surface.rgb = ApplySurfaceFog(surface.rgb, context, surface.a);
#endif
	// Multiplicative blends store a factor. Other forward surfaces store radiance.
	if (LS_FogBlend != 5) surface.rgb = LS_EncodeRadiance(surface.rgb);
	return surface;
}
