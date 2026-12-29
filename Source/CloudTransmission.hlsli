// Shared by the native sky, Forward+ materials, ray queries and CPU probes.
// The material library stringifies the same functions that DXC includes here.
#ifndef LS_CLOUD_SOURCE
#define LS_CLOUD_SOURCE(body) body
#endif

LS_CLOUD_SOURCE(
float LS_CloudHash(float2 p)
{
	float x = frac(p.x * .1031f);
	float y = frac(p.y * .11369f);
	float z = frac(p.x * .13787f);
	float shift = x * (y + 19.19f) + y * (z + 19.19f) + z * (x + 19.19f);
	return frac(((x + shift) + (y + shift)) * (z + shift));
}
)

LS_CLOUD_SOURCE(
float LS_CloudNoise(float2 p)
{
	float2 q = float2(floor(p.x), floor(p.y));
	float2 t = p - q;
	t.x = t.x * t.x * (3 - 2 * t.x);
	t.y = t.y * t.y * (3 - 2 * t.y);
	return lerp(lerp(LS_CloudHash(q), LS_CloudHash(q + float2(1, 0)), t.x),
		lerp(LS_CloudHash(q + float2(0, 1)), LS_CloudHash(q + float2(1, 1)), t.x), t.y);
}
)

LS_CLOUD_SOURCE(
float LS_CloudMask(float3 ray, float4 sky, float blur)
{
	float s = sin(sky.w);
	float c = cos(sky.w);
	float2 p = float2(ray.x * c - ray.z * s, ray.z * c + ray.x * s);
	p = p * 1.65f / max(.06f, ray.y + .08f) + sky.z * float2(1, .28f);
	float density = 0;
	float weight = .53f;
	for (int octave = 0; octave < 5; ++octave)
	{
		float detail = saturate(1 - blur * (octave + .5f));
		density += weight * lerp(.5f, LS_CloudNoise(p), detail);
		p = float2(p.x * 1.66f - p.y * 1.18f, p.x * 1.18f + p.y * 1.66f);
		weight *= .49f;
	}
	float cover = smoothstep(.49f, .68f, density + sky.y - .5f);
	return cover * smoothstep(.01f, .16f, ray.y) * saturate(6 * sky.y);
}
)

LS_CLOUD_SOURCE(
float LS_CloudDensity(float3 p, float4 sky, float4 layer, float blur)
{
	float h = (p.y - layer.x) / max(layer.y, 1.f);
	float profile = smoothstep(0, .22f, h) * (1 - smoothstep(.55f, 1, h));
	if (profile <= 0) return 0;
	float s = sin(sky.w);
	float c = cos(sky.w);
	float2 uv = float2(p.x * c - p.z * s, p.z * c + p.x * s);
	uv = uv * (1.65f / layer.x) + sky.z * float2(1, .28f);
	float cell = LS_CloudNoise(uv + h * float2(.23f, .12f));
	float wisps = LS_CloudNoise(uv * 2.8f + h * float2(.1f, -.62f));
	float erosion = LS_CloudNoise(uv * 7.3f + h * float2(1.1f, .6f));
	float shape = lerp(.55f * cell + .28f * wisps + .17f * erosion, .5f, blur * .7f);
	return saturate((shape + sky.y - .82f) * 3.4f) * profile * saturate(6 * sky.y);
}
)

LS_CLOUD_SOURCE(
float LS_CloudTransmission(float3 p, float3 sun, float4 sky, float4 layer)
{
	if (sun.y <= 0 || sky.y <= 0 || p.y >= layer.x + layer.y) return 1;
	float altitude = max(.001f, sun.y);
	if (layer.y <= 0)
	{
		float3 hit = p + sun * ((layer.x - p.y) / altitude);
		return 1 - LS_CloudMask(normalize(hit), sky, 0);
	}
	float start = max(layer.x - p.y, 0.f);
	float span = layer.x + layer.y - (p.y + start);
	float density = 0;
	for (int i = 0; i < 3; ++i)
	{
		float3 sampleWS = p + sun * ((start + span * ((i + .5f) / 3)) / altitude);
		density += LS_CloudDensity(sampleWS, sky, layer, .15f);
	}
	return exp(-density * span * .018f / altitude);
}
)

#undef LS_CLOUD_SOURCE
