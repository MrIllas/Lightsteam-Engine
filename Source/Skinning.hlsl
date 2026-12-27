// One buffer per flight. Its prefix is the ordinary eight-float vertex stream.
[[vk::binding(0, 0)]] RWByteAddressBuffer mesh;
struct Offsets
{
	uint vertices;
	uint influences;
	uint palette;
	uint fallback;
};
[[vk::push_constant]] ConstantBuffer<Offsets> offsets;

float3 Transform(uint row, float4 value)
{
	return float3(dot(asfloat(mesh.Load4(row)), value),
		dot(asfloat(mesh.Load4(row + 16)), value),
		dot(asfloat(mesh.Load4(row + 32)), value));
}

[numthreads(64, 1, 1)]
void Skin(uint3 thread : SV_DispatchThreadID)
{
	uint index = thread.x;
	if (index >= offsets.vertices) return;
	uint vertex = index * 32;
	uint input = offsets.influences + index * 64;
	uint source = offsets.palette + (offsets.fallback + 1) * 96 + vertex;
	float4 position = float4(asfloat(mesh.Load3(source)), 1);
	float4 normal = float4(asfloat(mesh.Load3(source + 12)), 0);
	float3 p = 0;
	float3 n = 0;
	for (uint j = 0; j < 8; ++j)
	{
		float weight = asfloat(mesh.Load(input + 32 + j * 4));
		uint joint = mesh.Load(input + j * 4);
		if (weight == 0)
		{
			if (j != 0) break;
			weight = 1;
			joint = offsets.fallback;
		}
		uint matrix = offsets.palette + joint * 96;
		p += weight * Transform(matrix, position);
		n += weight * Transform(matrix + 48, normal);
	}
	mesh.Store3(vertex, asuint(p));
	mesh.Store2(vertex + 24, mesh.Load2(source + 24));
	mesh.Store3(vertex + 12, asuint(dot(n, n) > 1e-12 ? normalize(n) : n));
}
