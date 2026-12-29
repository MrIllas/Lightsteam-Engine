#include "Internal/SurfaceOutput.hlsli"

#ifndef LS_DISABLE_POLYX
#include "Polyx/WallReveal.hlsl"
#endif

// Keep author-defined interpolators intact. Only the motion and instance
// variants need additional data, reserved at the end of the TEXCOORD range.
struct LS_MeshVaryings
{
	Varyings data;
#if LS_PASS == 2
	float4 currentClip : TEXCOORD14;
	float4 previousClip : TEXCOORD15;
#elif LS_PASS == 5
	nointerpolation uint instanceID : TEXCOORD15;
#endif
};

#if LS_PASS == 5
LS_MeshVaryings LS_Vertex(SurfaceVertex vertex, uint instanceID : SV_InstanceID, uint vertexID : SV_VertexID)
#elif LS_PASS == 2
LS_MeshVaryings LS_Vertex(SurfaceVertex vertex, float3 previousPosition : PREVIOUSPOSITION, uint vertexID : SV_VertexID)
#else
LS_MeshVaryings LS_Vertex(SurfaceVertex vertex, uint vertexID : SV_VertexID)
#endif
{
	LS_MeshVaryings output;
#if LS_PASS == 5
	LS_Instance = instanceID;
	output.instanceID = instanceID;
#endif
	output.data = LS_MESH_VERTEX(vertex, vertexID, _Time.y);
#if LS_PASS == 2
	// Repeat the same deformation on the previous skinned position. The
	// previous MVP already includes the object's transform for that frame.
	vertex.position = previousPosition;
	Varyings previous = LS_MESH_VERTEX(vertex, vertexID, LS_ObjectSettings.z);
	output.currentClip = output.data.position;
	output.previousClip = mul(LS_PreviousMVP, float4(WorldToObjectPos(previous.world), 1));
#endif
	return output;
}

#if LS_PASS == 1
void LS_Fragment(LS_MeshVaryings input, bool front : SV_IsFrontFace)
#else
float4 LS_Fragment(LS_MeshVaryings input, bool front : SV_IsFrontFace) : SV_Target
#endif
{
#if LS_PASS == 5
	LS_Instance = input.instanceID;
#endif
	Varyings data = input.data;
	if (!front) data.normal = -data.normal;
	// Reuse all authored clip tests. An inout fragment can also supply a
	// normal-mapped world normal to the ink and reflection captures.
	float4 color = LS_MESH_FRAGMENT(data);
#ifndef LS_DISABLE_POLYX
	LS_RevealWall(input.data.position);
#endif
#if LS_PASS == 1
	return;
#elif LS_PASS == 2
	return LS_Motion(input.currentClip, input.previousClip);
#elif LS_PASS == 3
	return SelectionMask(input.data.position.z);
#elif LS_PASS == 4
	return CaptureMask(LS_Unit(data.normal), color.a);
#else
	LightingContext context = GetLightingContext(data.world, data.normal, input.data.position.xy);
	return LS_SurfaceOutput(context, input.data.position, color);
#endif
}
