// One invocation per mesh vertex. The ray acceleration structure and the
// hit shader both read this stream. It keeps the 72-byte mesh vertex stride
// and reuses the tangent slot for radiance and the two optional factors.
[[vk::binding(0, 3)]] RWByteAddressBuffer LS_RayOutput;

float4 LS_RayVertex(SurfaceVertex vertex, uint vertexID : SV_VertexID) : SV_Position
{
#ifdef LS_MESH_VERTEX
	Varyings moved = LS_MESH_VERTEX(vertex, vertexID, _Time.y);
	vertex.position = WorldToObjectPos(moved.world);
	vertex.normal = LS_Unit(mul(moved.normal, (float3x3)LS_ObjectToWorld));
	vertex.uv = moved.uv;
#elif defined(LS_DEFORM)
	LS_DEFORM(vertex, _Time.y);
#endif
	RaySurface surface;
	surface.tint = 1;
	surface.emission = 0;
	surface.metallic = -1;
	surface.roughness = -1;
#ifdef LS_RAY_SURFACE
	LS_RAY_SURFACE(vertex, surface);
#endif
	uint offset = vertexID * 72;
	LS_RayOutput.Store3(offset, asuint(vertex.position));
	LS_RayOutput.Store3(offset + 12, asuint(vertex.normal));
	LS_RayOutput.Store2(offset + 24, asuint(vertex.uv));
	LS_RayOutput.Store3(offset + 32, asuint(max(0, surface.emission)));
	LS_RayOutput.Store(offset + 44, f32tof16(surface.metallic) | (f32tof16(surface.roughness) << 16));
	LS_RayOutput.Store4(offset + 48, asuint(surface.tint * (LS_ObjectSettings.x > 0 ? vertex.color : 1)));
	LS_RayOutput.Store2(offset + 64, asuint(vertex.uv1));
	return float4(0, 0, 0, 1);
}

float4 LS_RayFragment() : SV_Target
{
	return 0;
}
