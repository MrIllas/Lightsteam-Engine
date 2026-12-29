#if !defined(LIGHTSTEAM_RAYS_INCLUDED) && !defined(LS_DISABLE_RAYS)
#define LIGHTSTEAM_RAYS_INCLUDED

// Edge-aware reconstruction of the camera's ray samples. Invalid or disoccluded
// pixels retain the ordinary atlas, probes and sky, including on transparent draws.
float4 LS_RayLighting(LightingContext context, uint component, out float coverage)
{
	coverage = 0;
	float4 sum = 0;
	if (!LS_ExtendedLighting || LS_RaySettings.x <= 0) return sum;
	uint2 grid = uint2(LS_RaySettings.xy);
	float2 uv = GetScreenUV(context.pixelPosition);
	float2 cell = uv * grid - .5;
	float eye = abs(mul(LS_MATRIX_V, float4(context.positionWS, 1)).z);
	float total = 0;
	[unroll] for (int i = 0; i < 4; ++i)
	{
		int2 shift = int2(i & 1, i >> 1);
		int2 pixel = clamp(int2(floor(cell)) + shift, 0, int2(grid) - 1);
		uint offset = uint(pixel.y * grid.x + pixel.x) * 32;
		uint4 data = LS_RayResults.Load4(offset);
		if (!data.w) continue;
		float3 normal = float3(data.y & 255, (data.y >> 8) & 255, (data.y >> 16) & 255) / 127.5 - 1;
		float delta = abs(LinearEyeDepth(asfloat(data.x)) - eye);
		float accept = saturate(1 - delta / max(.004, eye * .009)) * saturate(2 * dot(normal, context.normalWS));
		float2 weights = lerp(1 - frac(cell), frac(cell), shift);
		float weight = weights.x * weights.y * accept;
		float4 sampleValue;
		if (component == 0)
			sampleValue = float4(data.z & 255, (data.z >> 8) & 255, (data.z >> 16) & 255, data.z >> 24) / 255;
		else
		{
			uint2 packed = LS_RayResults.Load2(offset + 8 + component * 8);
			sampleValue = f16tof32(uint4(packed & 65535, packed >> 16));
			sampleValue.rgb *= 256;
		}
		sum += sampleValue * weight;
		total += weight;
	}
	coverage = saturate(total * 4);
	return sum / max(total, 1e-6);
}

#endif
