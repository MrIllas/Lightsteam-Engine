// Compile with DXC -spirv -fspv-target-env=vulkan1.3 -T cs_6_6 -E Trace.
// The Forward+ material owns the BRDF. This pass supplies visibility and incident light only.
struct Light
{
	float4 position, direction, color, spot;
};

struct RayMap
{
	float4 color, uv, parameters;
	uint texels[64];
};

struct Instance
{
	RayMap albedo, emission;
	uint64_t vertices;
	uint64_t indices;
};

struct Result
{
	uint4 surface;
	uint4 light;
};

[[vk::binding(0)]] RaytracingAccelerationStructure scene;
[[vk::binding(1)]] Texture2D<float> depthImage;
[[vk::binding(2)]] StructuredBuffer<Instance> instances;
[[vk::binding(3)]] RWStructuredBuffer<Result> output;
[[vk::binding(4)]] StructuredBuffer<Result> previous;
[[vk::binding(5)]] cbuffer Camera
{
	float4x4 inverseVP, previousVP;
	float4 camera, forward, ambient;
	uint width, height, samples, frame;
	float maxDistance, sunRadius;
	uint flags, history;
	Light lights[4];
	float4 settings[4];
};

float4 Unpack(uint x)
{
	return float4(x & 255, (x >> 8) & 255, (x >> 16) & 255, x >> 24) / 255;
}

uint Pack(float4 value)
{
	uint4 q = uint4(saturate(value) * 255 + .5);
	return q.x | (q.y << 8) | (q.z << 16) | (q.w << 24);
}

uint2 Encode(float4 value)
{
	// Preserve daylight radiance in the history even when scene-linear values exceed half range.
	value.rgb /= 256;
	uint4 q = f32tof16(clamp(value, 0, 65504));
	return q.xy | (q.zw << 16);
}

float4 Decode(uint2 value)
{
	return f16tof32(uint4(value & 65535, value >> 16)) * float4(256, 256, 256, 1);
}

float Random(inout uint seed)
{
	seed = seed * 747796405u + 2891336453u;
	uint x = ((seed >> ((seed >> 28u) + 4u)) ^ seed) * 277803737u;
	return ((x >> 22u) ^ x) * 2.32830643654e-10;
}

float3 Tangent(float3 n)
{
	return normalize(cross(abs(n.y) < .99 ? float3(0, 1, 0) : float3(1, 0, 0), n));
}

float3 Disk(float3 axis, inout uint seed)
{
	float3 t = Tangent(axis);
	float a = Random(seed) * 6.2831853;
	return (cos(a) * t + sin(a) * cross(axis, t)) * sqrt(Random(seed));
}

uint64_t Address(uint id, uint index)
{
	uint64_t address = instances[id].indices;
	if (address != 0) index = vk::RawBufferLoad<uint>(address + 4 * index);
	return instances[id].vertices + index * 72;
}

float Wrap(float t, uint mode)
{
	if (mode == 1) return saturate(t);
	if (mode == 2) return 1 - abs(1 - 2 * frac(.5 * t));
	return frac(t);
}

float4 ReadMap(uint id, uint primitive, float2 bary, bool glow)
{
	float4 p = glow ? instances[id].emission.parameters : instances[id].albedo.parameters;
	float4 color = glow ? instances[id].emission.color : instances[id].albedo.color;
	if (p.w == 0) return color;
	uint flags = uint(p.z);
	uint offset = (flags & 1) ? 64 : 24;
	float2 a = vk::RawBufferLoad<float2>(Address(id, primitive * 3) + offset);
	float2 b = vk::RawBufferLoad<float2>(Address(id, primitive * 3 + 1) + offset);
	float2 c = vk::RawBufferLoad<float2>(Address(id, primitive * 3 + 2) + offset);
	float4 transform = glow ? instances[id].emission.uv : instances[id].albedo.uv;
	float2 uv = (a + (b - a) * bary.x + (c - a) * bary.y) * transform.xy;
	uv = uv * cos(p.y) + float2(-uv.y, uv.x) * sin(p.y) + transform.zw;
	uv = float2(Wrap(uv.x, (flags >> 1) & 3), Wrap(uv.y, (flags >> 3) & 3));
	uint2 cell = min(uint2(uv * 8), 7u);
	uint index = cell.x + cell.y * 8;
	float4 texel = Unpack(glow ? instances[id].emission.texels[index] : instances[id].albedo.texels[index]);
	if (p.w > 1)
		texel.rgb = select(texel.rgb <= .04045, texel.rgb / 12.92, pow((texel.rgb + .055) / 1.055, 2.4));
	return color * texel;
}

void Intersect(inout RayQuery<RAY_FLAG_NONE> query, RayDesc ray, uint mask, uint mode)
{
	query.TraceRayInline(scene, mode, mask, ray);
	while (query.Proceed())
	{
		uint id = query.CandidateInstanceID();
		if (ReadMap(id, query.CandidatePrimitiveIndex(), query.CandidateTriangleBarycentrics(), false).a >= instances[id].albedo.parameters.x)
			query.CommitNonOpaqueTriangleHit();
	}
}

float Visibility(float3 originWS, float3 axis, float distance, uint light)
{
	if (settings[light].x == 0 || distance < .001) return 1;
	RayDesc ray = {originWS, .0002, axis, distance};
	RayQuery<RAY_FLAG_NONE> query;
	Intersect(query, ray, 1u << light, RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH);
	return query.CommittedStatus() == COMMITTED_TRIANGLE_HIT ? 1 - settings[light].x : 1;
}

float4 Incoming(float3 originWS, float3 axis)
{
	RayDesc ray = {originWS, .0002, axis, maxDistance};
	RayQuery<RAY_FLAG_NONE> query;
	Intersect(query, ray, 16, RAY_FLAG_NONE);
	if (query.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return 0;
	uint id = query.CommittedInstanceID();
	uint index = query.CommittedPrimitiveIndex();
	float2 bary = query.CommittedTriangleBarycentrics();
	float3 color = ReadMap(id, index, bary, false).rgb;
	float3 emission = ReadMap(id, index, bary, true).rgb;
	color *= 1 - instances[id].emission.parameters.x;
	float3 a = vk::RawBufferLoad<float3>(Address(id, index * 3));
	float3 b = vk::RawBufferLoad<float3>(Address(id, index * 3 + 1));
	float3 c = vk::RawBufferLoad<float3>(Address(id, index * 3 + 2));
	float3 n = normalize(mul(cross(b - a, c - a), (float3x3)query.CommittedWorldToObject3x4()));
	if (dot(n, axis) > 0) n = -n;
	float3 hit = originWS + axis * query.CommittedRayT() + n * .001;
	float3 energy = ambient.rgb;
	[loop] for (uint i = 0; i < 4; ++i)
	{
		Light light = lights[i];
		if (!any(light.color.rgb > 0)) continue;
		float3 l = -light.direction.xyz;
		float distance = maxDistance, weight = 1;
		if (light.position.w > 0)
		{
			float3 delta = light.position.xyz - hit;
			distance = length(delta);
			if (distance <= .001 || distance >= light.color.w) continue;
			l = delta / distance;
			float fade = saturate(1 - pow(distance / light.color.w, 4));
			float facing = dot(-l, light.direction.xyz);
			float cone = saturate(facing * light.spot.x + light.spot.y);
			weight = fade * fade * cone * cone / max(.01, distance * distance);
			if (light.spot.z == 3)
				weight = fade * fade * saturate(facing) / (distance * distance + light.spot.x * light.spot.y * .31831);
		}
		float nl = saturate(dot(n, l));
		if (nl > 0 && weight > 0)
			energy += light.color.rgb * (.31831 * weight * nl * Visibility(hit, l, min(distance, maxDistance), i));
	}
	return float4(energy * color + emission, 1);
}

float3 Position(int2 cell, uint2 size)
{
	cell = clamp(cell, 0, int2(size) - 1);
	float z = depthImage.Load(int3(cell, 0));
	float4 p = mul(inverseVP, float4(((cell + .5) / size) * 2 - 1, z, 1));
	return p.xyz / max(p.w, 1e-8);
}

float3 Slope(float3 originWS, int2 cell, int2 axis, uint2 size)
{
	float3 a = originWS - Position(cell - axis, size);
	float3 b = Position(cell + axis, size) - originWS;
	if (any(and(cell == 0, axis != 0))) return b;
	if (any(cell + axis >= int2(size))) return a;
	return dot(a, a) < dot(b, b) ? a : b;
}

[numthreads(8, 8, 1)]
void Trace(uint2 pixel : SV_DispatchThreadID)
{
	if (pixel.x >= width || pixel.y >= height) return;
	uint address = pixel.y * width + pixel.x;
	uint2 size;
	depthImage.GetDimensions(size.x, size.y);
	int2 cell = int2((pixel + .5) / float2(width, height) * size);
	float depth = depthImage.Load(int3(cell, 0));
	if (depth >= 1)
	{
		output[address] = (Result)0;
		return;
	}
	float3 p = Position(cell, size);
	float eye = dot(p - camera.xyz, forward.xyz);
	float3 v = forward.w > .5 ? -forward.xyz : normalize(camera.xyz - p);
	float3 n = cross(Slope(p, cell, int2(1, 0), size), Slope(p, cell, int2(0, 1), size));
	if (dot(n, n) < 1e-24) n = v;
	n = normalize(n);
	if (dot(v, n) < 0) n = -n;
	uint seed = address ^ (frame * 2654435761u);
	float4 shadow = 0, diffuse = 0, reflected = 0;
	[loop] for (uint sampleIndex = 0; sampleIndex < samples; ++sampleIndex)
	{
		[loop] for (uint i = 0; i < 4; ++i)
		{
			if (settings[i].w == 0 || eye >= settings[i].y) continue;
			Light light = lights[i];
			float3 l = -light.direction.xyz;
			float distance = maxDistance;
			if (light.position.w > 0)
			{
				float3 delta = light.position.xyz - p;
				if (length(delta) >= light.color.w) continue;
				if (light.spot.z == 3)
				{
					float3 axis = light.direction.xyz;
					float3 u = Tangent(axis);
					float angle = light.position.w - 4;
					u = u * cos(angle) + cross(axis, u) * sin(angle);
					delta += (Random(seed) - .5) * light.spot.x * u + (Random(seed) - .5) * light.spot.y * cross(axis, u);
				}
				distance = max(.0001, length(delta));
				l = delta / distance;
			}
			else if (sunRadius > 0) l = normalize(l + Disk(l, seed) * sunRadius);
			float3 origin = p + n * (dot(n, l) < 0 ? -settings[i].z : settings[i].z);
			float fade = saturate(10 * (1 - eye / settings[i].y));
			shadow[i] += (1 - Visibility(origin, l, min(distance, maxDistance), i)) * fade;
		}
		float3 origin = p + n * max(.001, eye * .00005);
		if (flags & 1)
		{
			float3 disk = Disk(n, seed);
			diffuse += Incoming(origin, disk + n * sqrt(saturate(1 - dot(disk, disk))));
		}
	}
	if (flags & 2)
	{
		float3 origin = p + n * max(.001, eye * .00005);
		reflected = Incoming(origin, reflect(-v, n));
	}
	float weight = 1;
	shadow /= samples;
	diffuse /= samples;
	float4 prior = mul(previousVP, float4(p, 1));
	float2 uv = prior.xy / max(prior.w, 1e-6) * .5 + .5;
	if (history && prior.w > 0 && all(uv > 0) && all(uv < 1))
	{
		uint2 at = uint2(uv * float2(width, height));
		Result old = previous[at.y * width + at.x];
		float3 normal = Unpack(old.surface.y).xyz * 2 - 1;
		if (abs(prior.z / prior.w - asfloat(old.surface.x)) < max(.000002, .008 * (1 - prior.z / prior.w)) && dot(n, normal) > .95)
		{
			float4 last = Unpack(old.surface.z);
			weight = min(12, 1 + (old.surface.w & 255));
			shadow = lerp(last, shadow, max(1 / weight, abs(last - shadow) * .42));
			diffuse = lerp(Decode(old.light.xy), diffuse, 1 / weight);
			float4 specular = Decode(old.light.zw);
			float delta = length(specular.rgb - reflected.rgb) / (.01 + length(reflected.rgb) + length(specular.rgb));
			reflected = lerp(specular, reflected, max(1 / weight, saturate(delta * 2)));
		}
	}
	Result value;
	value.surface = uint4(asuint(depth), Pack(float4(n * .5 + .5, 1)), Pack(shadow), uint(weight));
	value.light = uint4(Encode(diffuse), Encode(reflected));
	output[address] = value;
}
