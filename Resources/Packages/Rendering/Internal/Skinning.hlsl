// One buffer per flight. Its prefix matches Graphics::VertexData.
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
	uint vertex = index * 72;
	uint input = offsets.influences + index * 64;
	uint source = offsets.palette + (offsets.fallback + 1) * 96 + vertex;
	float4 position = float4(asfloat(mesh.Load3(source)), 1);
	float4 normal = float4(asfloat(mesh.Load3(source + 12)), 0);
	float4 tangent = asfloat(mesh.Load4(source + 32));
	float3 bitangent = cross(normal.xyz, tangent.xyz) * tangent.w;
	float3 p = 0;
	float3 n = 0;
	float3 t = 0;
	float3 b = 0;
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
		t += weight * Transform(matrix, float4(tangent.xyz, 0));
		b += weight * Transform(matrix, float4(bitangent, 0));
	}
	if (dot(n, n) > 1e-12) n = normalize(n);
	t -= n * dot(t, n);
	if (dot(t, t) <= 1e-12)
	{
		t = abs(n.x) < 0.9 ? float3(1, 0, 0) : float3(0, 1, 0);
		t -= n * dot(t, n);
	}
	t = normalize(t);
	float handedness = dot(cross(n, t), b) < 0 ? -1 : 1;
	mesh.Store3(vertex, asuint(p));
	mesh.Store3(vertex + 12, asuint(n));
	mesh.Store2(vertex + 24, mesh.Load2(source + 24));
	mesh.Store4(vertex + 32, asuint(float4(t, handedness)));
	mesh.Store4(vertex + 48, mesh.Load4(source + 48));
	mesh.Store2(vertex + 64, mesh.Load2(source + 64));
}
