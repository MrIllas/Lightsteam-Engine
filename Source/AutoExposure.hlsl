// A fixed 64 x 64 stratified grid keeps the cost independent of the output size.
// R32_SFLOAT retains the previous stop value between camera frames.
[[vk::binding(0, 0)]] RWTexture2D<float> exposure;
[[vk::binding(1, 0)]] Texture2D<float4> hdr;
struct Settings
{
	uint2 size;
	float response;
	float sceneScale;
};
[[vk::push_constant]] ConstantBuffer<Settings> settings;
groupshared uint histogram[256];

[numthreads(8, 8, 1)]
void Meter(uint index : SV_GroupIndex, uint3 lane : SV_GroupThreadID)
{
	histogram[index] = 0;
	histogram[index + 64] = 0;
	histogram[index + 128] = 0;
	histogram[index + 192] = 0;
	GroupMemoryBarrierWithGroupSync();
	for (uint y = 0; y < 64; y += 8)
	{
		for (uint x = 0; x < 64; x += 8)
		{
			uint2 pixel = (2 * (uint2(x, y) + lane.xy) + 1) * settings.size / 128;
			float3 rgb = hdr.Load(int3(pixel, 0)).rgb;
			float luma = dot(rgb, float3(0.2126, 0.7152, 0.0722));
			float stops = clamp(log2(max(luma * abs(settings.sceneScale), exp2(-16.0))), -16, 24);
			InterlockedAdd(histogram[uint(round((stops + 16) * (255.0 / 40.0)))], 1);
		}
	}
	GroupMemoryBarrierWithGroupSync();
	if (index != 0) return;

	// Reject the darkest and brightest 5% so a small highlight cannot dim the entire frame.
	uint seen = 0;
	float total = 0;
	for (uint bin = 0; bin < 256; bin++)
	{
		uint next = seen + histogram[bin];
		uint count = clamp(next, 205u, 3891u) - clamp(seen, 205u, 3891u);
		total += float(count) * (bin * (40.0 / 255.0) - 16);
		seen = next;
	}
	float target = clamp(log2(0.18) - total / 3686.0, -24, 8);
	if (settings.sceneScale > 0)
	{
		float last = exposure[uint2(0, 0)];
		target = lerp(last, target, settings.response);
	}
	exposure[uint2(0, 0)] = target;
}
