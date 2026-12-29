// Compile with DXC -spirv -fspv-target-env=vulkan1.3 -T cs_6_6 for Trace and FilterRadiance.
// The Forward+ receiver owns the final BRDF. Secondary hits share its isotropic lobe.
#include "../ShaderLibrary/SpecularBRDF.hlsli"
#include "../ShaderLibrary/CloudTransmission.hlsli"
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
	RayMap albedo, emission, factors;
	uint64_t vertices;
	uint64_t indices;
};

[[vk::binding(0)]] RaytracingAccelerationStructure scene;
[[vk::binding(1)]] Texture2D<float> depthImage;
[[vk::binding(2)]] StructuredBuffer<Instance> instances;
[[vk::binding(3)]] RWByteAddressBuffer output;
[[vk::binding(4)]] ByteAddressBuffer previous;
[[vk::binding(5)]] cbuffer Camera
{
	float4x4 inverseVP, previousVP;
	float4 camera, forward, ambient;
	uint width, height, samples, frame;
	float maxDistance, sunRadius;
	uint flags, history;
	uint lightCount, sunIndex, captureSurface, useMotion;
	float4 jitterDelta;
	float4 worldSky, cloudLayer;
	Light lights[32];
	float4 settings[32];
};
[[vk::binding(6)]] Texture2D<float4> surfaceImage;
[[vk::binding(7)]] Texture2D<float4> motionImage;
#ifdef LS_TEXTURED_HITS
[[vk::binding(8)]] Texture2D<float4> hitTextures[64];
[[vk::binding(9)]] SamplerState hitLinear;
[[vk::binding(10)]] SamplerState hitPoint;
#endif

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

float4 ReadMap(uint id, uint primitive, float2 bary, uint channel)
{
	float4 p = channel == 2 ? instances[id].factors.parameters :
		channel == 1 ? instances[id].emission.parameters : instances[id].albedo.parameters;
	float4 color = channel == 2 ? instances[id].factors.color :
		channel == 1 ? instances[id].emission.color : instances[id].albedo.color;
	if (p.w == 0) return color;
	uint flags = uint(p.z);
	uint offset = (flags & 1) ? 64 : 24;
	float2 a = vk::RawBufferLoad<float2>(Address(id, primitive * 3) + offset);
	float2 b = vk::RawBufferLoad<float2>(Address(id, primitive * 3 + 1) + offset);
	float2 c = vk::RawBufferLoad<float2>(Address(id, primitive * 3 + 2) + offset);
	float4 transform = channel == 2 ? instances[id].factors.uv :
		channel == 1 ? instances[id].emission.uv : instances[id].albedo.uv;
	float2 uv = (a + (b - a) * bary.x + (c - a) * bary.y) * transform.xy;
	uv = uv * cos(p.y) + float2(-uv.y, uv.x) * sin(p.y) + transform.zw;
	uv = float2(Wrap(uv.x, (flags >> 1) & 3), Wrap(uv.y, (flags >> 3) & 3));
#ifdef LS_TEXTURED_HITS
	if (p.w < 0)
	{
		uint slot = NonUniformResourceIndex(uint(-p.w) - 1);
		if (flags & 32) return color * hitTextures[slot].SampleLevel(hitPoint, uv, 0);
		// A repeating sampler blends across tile seams. Clamp or mirrored
		// axes instead stop at the centers of the outermost texels.
		if (flags & 30)
		{
			uint imageWidth, imageHeight;
			hitTextures[slot].GetDimensions(imageWidth, imageHeight);
			float2 edge = .5 / float2(imageWidth, imageHeight);
			if (flags & 6) uv.x = clamp(uv.x, edge.x, 1 - edge.x);
			if (flags & 24) uv.y = clamp(uv.y, edge.y, 1 - edge.y);
		}
		return color * hitTextures[slot].SampleLevel(hitLinear, uv, 0);
	}
#endif
	uint2 cell = min(uint2(uv * 8), 7u);
	uint index = cell.x + cell.y * 8;
	float4 texel = Unpack(channel == 2 ? instances[id].factors.texels[index] :
		channel == 1 ? instances[id].emission.texels[index] : instances[id].albedo.texels[index]);
	if (p.w > 1)
		texel.rgb = select(texel.rgb <= .04045, texel.rgb / 12.92, pow((texel.rgb + .055) / 1.055, 2.4));
	return color * texel;
}

// Primary and secondary coverage share the same interpolated tint. Bit 6
// selects original vertex paint and bit 7 a generated stream whose tint
// already includes the material's vertex-paint choice.
float4 HitAlbedo(uint id, uint index, float2 bary)
{
	float4 base = ReadMap(id, index, bary, 0);
	if (uint(instances[id].albedo.parameters.z) & (64 | 128))
	{
		float4 a = vk::RawBufferLoad<float4>(Address(id, index * 3) + 48);
		float4 b = vk::RawBufferLoad<float4>(Address(id, index * 3 + 1) + 48);
		float4 c = vk::RawBufferLoad<float4>(Address(id, index * 3 + 2) + 48);
		base *= a * (1 - bary.x - bary.y) + b * bary.x + c * bary.y;
	}
	return base;
}

float2 HitFactors(uint64_t vertex, float2 inherited)
{
	uint packed = vk::RawBufferLoad<uint>(vertex + 44);
	float2 value = f16tof32(uint2(packed & 65535, packed >> 16));
	return select(value < 0, inherited, saturate(value));
}

void Intersect(inout RayQuery<RAY_FLAG_NONE> query, RayDesc ray, uint mask, uint mode)
{
	query.TraceRayInline(scene, mode, mask, ray);
	while (query.Proceed())
	{
		uint id = query.CandidateInstanceID();
		if (HitAlbedo(id, query.CandidatePrimitiveIndex(), query.CandidateTriangleBarycentrics()).a >= instances[id].albedo.parameters.x)
			query.CommitNonOpaqueTriangleHit();
	}
}

float Visibility(float3 originWS, float3 axis, float distance, uint light)
{
	if (settings[light].x == 0 || distance < .001) return 1;
	RayDesc ray = {originWS, .0002, axis, distance};
	RayQuery<RAY_FLAG_NONE> query;
	uint maskSlot = light < 4 ? light : uint(settings[light].w);
	Intersect(query, ray, 1u << maskSlot, RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH);
	return query.CommittedStatus() == COMMITTED_TRIANGLE_HIT ? 1 - settings[light].x : 1;
}

float4 Incoming(float3 originWS, float3 axis, bool glossy, out float hitDistance)
{
	hitDistance = 0;
	RayDesc ray = {originWS, .0002, axis, maxDistance};
	RayQuery<RAY_FLAG_NONE> query;
	Intersect(query, ray, 16, RAY_FLAG_NONE);
	if (query.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return 0;
	uint id = query.CommittedInstanceID();
	uint index = query.CommittedPrimitiveIndex();
	float2 bary = query.CommittedTriangleBarycentrics();
	hitDistance = query.CommittedRayT();
	float3 color = saturate(HitAlbedo(id, index, bary).rgb);
	float3 emission = ReadMap(id, index, bary, 1).rgb;
	float2 factors = 0;
	if (glossy || instances[id].factors.color.b > 0) factors = saturate(ReadMap(id, index, bary, 2).bg);
	uint64_t va = Address(id, index * 3);
	uint64_t vb = Address(id, index * 3 + 1);
	uint64_t vc = Address(id, index * 3 + 2);
	if (uint(instances[id].albedo.parameters.z) & 128)
	{
		float w = 1 - bary.x - bary.y;
		emission += vk::RawBufferLoad<float3>(va + 32) * w +
			vk::RawBufferLoad<float3>(vb + 32) * bary.x + vk::RawBufferLoad<float3>(vc + 32) * bary.y;
		factors = HitFactors(va, factors) * w +
			HitFactors(vb, factors) * bary.x + HitFactors(vc, factors) * bary.y;
	}
	float3 diffuse = color * (1 - factors.x);
	float ior = max(1, instances[id].factors.parameters.x);
	float3 f0 = lerp(DielectricF0(ior), color, factors.x);
	float alpha = RoughnessToAlpha(factors.y);
	float3 a = vk::RawBufferLoad<float3>(va);
	float3 b = vk::RawBufferLoad<float3>(vb);
	float3 c = vk::RawBufferLoad<float3>(vc);
	float3 n = normalize(mul(cross(b - a, c - a), (float3x3)query.CommittedWorldToObject3x4()));
	if (dot(n, axis) > 0) n = -n;
	float3 hit = originWS + axis * hitDistance + n * .001;
	if (glossy)
	{
		float3 normal = vk::RawBufferLoad<float3>(va + 12) * (1 - bary.x - bary.y) +
			vk::RawBufferLoad<float3>(vb + 12) * bary.x + vk::RawBufferLoad<float3>(vc + 12) * bary.y;
		normal = mul(normal, (float3x3)query.CommittedWorldToObject3x4());
		if (dot(normal, normal) > 1e-12) n = normalize(dot(normal, axis) > 0 ? -normal : normal);
	}
	float nv = max(.0001, -dot(n, axis));
	float3 energy = ambient.rgb * (diffuse * (1 - f0) + (glossy ? f0 : 0));
	[loop] for (uint i = 0; i < lightCount; ++i)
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
		if (nl <= 0 || weight <= 0) continue;
		if (i == sunIndex && cloudLayer.z > 0)
			weight *= lerp(1, LS_CloudTransmission(hit, l, worldSky, cloudLayer), cloudLayer.z);
		float3 response = .31831 * diffuse;
		if (glossy)
		{
			float3 h = normalize(l - axis);
			float3 fresnel = FresnelSchlick(f0, dot(h, l));
			response = (1 - fresnel) * response + fresnel * LS_GGX(nv, nl, saturate(dot(n, h)), alpha);
		}
		energy += response * light.color.rgb * (weight * nl * Visibility(hit, l, min(distance, maxDistance), i));
	}
	return float4(energy + emission, 1);
}

// Sample visible GGX normals in the view-aligned tangent frame (Heitz, JCGT 2018).
float3 GlossyDirection(float3 n, float3 v, float roughness, inout uint seed)
{
	float alpha = RoughnessToAlpha(roughness);
	float nv = saturate(dot(n, v));
	float3 stretched = normalize(alpha * v + (1 - alpha) * nv * n);
	float3 side = cross(n, stretched);
	side = dot(side, side) > 1e-10 ? normalize(side) : Tangent(n);
	float2 disk = Disk(float3(0, 0, 1), seed).xy;
	disk.y = lerp(sqrt(saturate(1 - disk.x * disk.x)), disk.y, .5 + .5 * dot(stretched, n));
	float3 projected = disk.x * side + disk.y * cross(stretched, side) +
		sqrt(saturate(1 - dot(disk, disk))) * stretched;
	float3 micro = normalize(alpha * projected + (1 - alpha) * max(0, dot(projected, n)) * n);
	return reflect(-v, micro);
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

// Keep temporal radiance at the end of the buffer. Filtering a previously
// filtered result would spread light across the receiver with every frame.
uint DiffuseHistory(uint address)
{
	return width * height * 32 + address * 8;
}

uint ReflectionHistory(uint address)
{
	return DiffuseHistory(address) + ((flags & 1) ? width * height * 8 : 0);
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
		output.Store4(address * 32, 0);
		output.Store4(address * 32 + 16, 0);
		return;
	}
	float3 p = Position(cell, size);
	float eye = dot(p - camera.xyz, forward.xyz);
	float3 v = forward.w > .5 ? -forward.xyz : normalize(camera.xyz - p);
	float3 n = cross(Slope(p, cell, int2(1, 0), size), Slope(p, cell, int2(0, 1), size));
	if (dot(n, n) < 1e-24) n = v;
	n = normalize(n);
	if (dot(v, n) < 0) n = -n;
	float3 shadingNormal = n;
	float roughness = 0;
	if (captureSurface)
	{
		float4 surface = surfaceImage.Load(int3(cell, 0));
		float3 mapped = surface.xyz * 2 - 1;
		if (dot(mapped, mapped) > .25 && dot(mapped, v) > 0) shadingNormal = normalize(mapped);
		roughness = saturate(surface.w);
	}
	bool traceReflection = (flags & 2) && roughness < .7;
	uint seed = address ^ (frame * 2654435761u);
	float4 shadow = 0, diffuse = 0, reflected = 0;
	float rayDistance = 0;
	float3 origin = p + n * max(.001, eye * .00005);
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
			float3 shadowOrigin = p + n * (dot(n, l) < 0 ? -settings[i].z : settings[i].z);
			float fade = saturate(10 * (1 - eye / settings[i].y));
			shadow[i] += (1 - Visibility(shadowOrigin, l, min(distance, maxDistance), i)) * fade;
		}
		float distanceToHit;
		if (flags & 1)
		{
			float3 disk = Disk(shadingNormal, seed);
			float3 direction = disk + shadingNormal * sqrt(saturate(1 - dot(disk, disk)));
			if (dot(direction, n) > 0) diffuse += Incoming(origin, direction, false, distanceToHit);
		}
		if (traceReflection)
		{
			float3 direction = GlossyDirection(shadingNormal, v, roughness, seed);
			if (dot(direction, n) > 0 && dot(direction, shadingNormal) > 0)
			{
				reflected += Incoming(origin, direction, true, distanceToHit);
				rayDistance += distanceToHit;
			}
		}
	}
	float weight = 1;
	rayDistance /= max(1, reflected.a);
	reflected /= samples;
	shadow /= samples;
	diffuse /= samples;
	float4 prior = mul(previousVP, float4(p, 1));
	float2 uv = prior.xy / max(prior.w, 1e-6) * .5 + .5;
	float expectedDepth = prior.z / max(prior.w, 1e-6);
	bool valid = history && prior.w > 0;
	if (valid && useMotion)
	{
		// Velocity is unjittered. Ray history stores the actual jittered sample grid.
		// Glass motion belongs to a different layer from this opaque receiver.
		float4 motion = motionImage.Load(int3(cell, 0));
		valid = motion.w >= .99;
		uv = (cell + .5) / size - motion.xy + jitterDelta.xy;
		expectedDepth = 1 - motion.z;
	}
	if (valid && all(uv > 0) && all(uv < 1))
	{
		uint2 at = uint2(uv * float2(width, height));
		uint index = at.y * width + at.x;
		uint4 old = previous.Load4(index * 32);
		float3 normal = Unpack(old.y).xyz * 2 - 1;
		float priorRoughness = Unpack(old.y).w;
		if (old.w && abs(expectedDepth - asfloat(old.x)) < max(.000002, .008 * (1 - expectedDepth)) &&
			dot(shadingNormal, normal) > .95 && abs(priorRoughness - roughness) < .04)
		{
			float4 last = Unpack(old.z);
			weight = min(12, 1 + (old.w & 255));
			shadow = lerp(last, shadow, max(1 / weight, abs(last - shadow) * .42));
			if (flags & 1) diffuse = lerp(Decode(previous.Load2(DiffuseHistory(index))), diffuse, 1 / weight);
			float priorDistance = f16tof32(old.w >> 16);
			float tolerance = .025 + (.035 + roughness * roughness) * rayDistance;
			// A broad GGX lobe sees several hit distances even on a static
			// surface. Keep rejecting changes of hit for sharp reflections.
			float broad = smoothstep(.08, .3, roughness);
			bool sameHit = abs(priorDistance - rayDistance) < tolerance;
			if (traceReflection && (sameHit || broad > 0))
			{
				float4 specular = Decode(previous.Load2(ReflectionHistory(index)));
				float delta = length(specular.rgb - reflected.rgb) / (.01 + length(reflected.rgb) + length(specular.rgb));
				float change = (sameHit ? saturate(delta * 2) : 1) * (1 - broad);
				if ((priorDistance == 0) != (rayDistance == 0)) change = max(change, .35);
				reflected = lerp(specular, reflected, max(1 / weight, change));
			}
		}
	}
	uint4 surfaceData = uint4(asuint(depth), Pack(float4(shadingNormal * .5 + .5, roughness)), Pack(shadow),
		uint(weight) | (f32tof16(min(rayDistance, 65504)) << 16));
	output.Store4(address * 32, surfaceData);
	output.Store4(address * 32 + 16, 0);
	if (flags & 2) output.Store2(ReflectionHistory(address), Encode(reflected));
	if (flags & 1) output.Store2(DiffuseHistory(address), Encode(diffuse));
}

[numthreads(8, 8, 1)]
void FilterRadiance(uint2 pixel : SV_DispatchThreadID)
{
	if (pixel.x >= width || pixel.y >= height) return;
	uint address = pixel.y * width + pixel.x;
	uint4 center = output.Load4(address * 32);
	if (!center.w) return;
	float4 surface = Unpack(center.y);
	float3 normal = surface.xyz * 2 - 1;
	float roughness = surface.w;
	float4 reflection = 0;
	if (flags & 2) reflection = Decode(output.Load2(ReflectionHistory(address)));
	float distanceToHit = f16tof32(center.w >> 16);
	bool glossy = (flags & 2) && roughness > .08 && roughness < .7;
	if (!(flags & 1) && !glossy)
	{
		output.Store2(address * 32 + 24, Encode(reflection));
		return;
	}
	float depth = asfloat(center.x);
	float2 grid = float2(width, height);
	float2 clip = (pixel + .5) * 2 / grid - 1;
	float4 world = mul(inverseVP, float4(clip, depth, 1));
	float3 origin = world.xyz / world.w;
	float3 stepX = mul(inverseVP, float4(2 / grid.x, 0, 0, 0)).xyz / world.w;
	float3 stepY = mul(inverseVP, float4(0, 2 / grid.y, 0, 0)).xyz / world.w;
	float footprint = max(.0001, max(length(stepX), length(stepY)));
	// Preserve contact detail and narrow highlights. Only broaden reflections
	// when their projected footprint spans neighbouring samples.
	float radius = roughness * roughness * distanceToHit / footprint;
	float blur = smoothstep(.08, .26, roughness);
	if (distanceToHit > 0) blur *= saturate(radius);
	float4 sum = 0;
	float total = 0;
	float4 glossySum = 0;
	float glossyTotal = 0;
	// Diffuse irradiance varies more slowly than a glossy reflection. Gather
	// over a larger footprint at low sample counts, keeping contact edges
	// through the same depth and normal tests. Read only the temporal tail.
	int extent = (flags & 1) && samples < 4 ? 4 : 2;
	[loop] for (int y = -extent; y <= extent; ++y)
	{
		[loop] for (int x = -extent; x <= extent; ++x)
		{
			int2 at = int2(pixel) + int2(x, y);
			if (any(at < 0) || any(at >= int2(width, height))) continue;
			uint index = uint(at.y) * width + uint(at.x);
			uint4 neighbor = output.Load4(index * 32);
			if (!neighbor.w) continue;
			float4 otherSurface = Unpack(neighbor.y);
			float3 n = otherSurface.xyz * 2 - 1;
			float facing = saturate(4 * dot(normal, n) - 3);
			float2 offset = float2(x, y);
			float4 other = mul(inverseVP, float4(clip + offset * 2 / grid, asfloat(neighbor.x), 1));
			float3 delta = other.xyz / other.w - origin;
			float separation = max(abs(dot(delta, normal)), abs(dot(delta, n)));
			float edge = facing * saturate(1 - separation / (2 * footprint));
			float squared = dot(offset, offset);
			if (flags & 1)
			{
				float weight = edge * exp2((extent == 4 ? -.085 : -.35) * squared);
				sum += Decode(output.Load2(DiffuseHistory(index))) * weight;
				total += weight;
			}
			if (glossy && otherSurface.w < .7 && abs(x) <= 2 && abs(y) <= 2)
			{
				float4 tap = Decode(output.Load2(ReflectionHistory(index)));
				float similarity = saturate(1 - abs(roughness - otherSurface.w) * 12);
				// Use geometry for both radiance and hit coverage. Absolute luminance
				// must not change the amount of fallback sky visible in a reflection.
				float w = edge * similarity * facing * facing * exp2(-.35 * squared);
				glossySum += tap * w;
				glossyTotal += w;
			}
		}
	}
	if (flags & 1) output.Store2(address * 32 + 16, Encode(sum / max(total, 1e-6)));
	if (glossyTotal > 0) reflection = lerp(reflection, glossySum / glossyTotal, blur);
	if (flags & 2) output.Store2(address * 32 + 24, Encode(reflection));
}
