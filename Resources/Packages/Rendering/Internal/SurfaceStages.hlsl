#include "Internal/SurfaceOutput.hlsli"

#if LS_PASS == 5
SurfaceInput LS_Vertex(SurfaceVertex vertex, uint instanceID : SV_InstanceID, uint vertexID : SV_VertexID)
#elif LS_PASS == 2
SurfaceInput LS_Vertex(SurfaceVertex vertex, float3 previousPosition : PREVIOUSPOSITION, uint vertexID : SV_VertexID)
#else
SurfaceInput LS_Vertex(SurfaceVertex vertex, uint vertexID : SV_VertexID)
#endif
{
	SurfaceInput result = (SurfaceInput)0;
#if LS_PASS == 5
	LS_Instance = instanceID;
	result.instanceID = instanceID;
#endif
	SurfaceVertex previous = vertex;
#if LS_PASS == 2
	previous.position = previousPosition;
#endif
	result.lightmapUV = GetLightmapUV(vertex.uv, vertex.uv1, vertexID);
#ifdef LS_DEFORM
	LS_DEFORM(vertex, _Time.y);
	LS_DEFORM(previous, LS_ObjectSettings.z);
#endif
	result.positionWS = ObjectToWorldPos(vertex.position);
	result.position = WorldToClipPos(result.positionWS);
	result.currentClip = result.position;
	result.previousClip = mul(LS_PreviousMVP, float4(previous.position, 1));
	result.normalWS = LS_Unit(mul(vertex.normal, (float3x3)LS_WorldToObject));
	float handedness = determinant((float3x3)LS_ObjectToWorld) < 0 ? -1 : 1;
	result.tangentWS = float4(mul((float3x3)LS_ObjectToWorld, vertex.tangent.xyz), vertex.tangent.w * handedness);
	result.uv = vertex.uv;
	result.uv1 = vertex.uv1;
	result.color = vertex.color;
#ifdef LS_VERTEX_LIGHTING
	// Cluster lookup needs raster pixels. Fall back to the nearest visible
	// tile for vertices outside the view whose triangles still cross it.
	float2 ndc = result.position.xy / max(1e-6, result.position.w);
	float2 local = (ndc * 0.5 + 0.5) * LS_Raster.zw;
	float2 pixel = LS_Raster.xy + clamp(local, 0.5, max(LS_Raster.zw - 0.5, 0.5));
	LightingContext context = GetLightingContext(result.positionWS, result.normalWS, pixel);
	result.vertexLight = LS_DirectDiffuse(context);
#endif
	return result;
}

#ifndef LS_DISABLE_POLYX

#include "Polyx/WallReveal.hlsl"

#endif
#if LS_PASS == 1
void LS_Fragment(SurfaceInput input, bool front : SV_IsFrontFace)
#else
float4 LS_Fragment(SurfaceInput input, bool front : SV_IsFrontFace) : SV_Target
#endif
{
#if LS_PASS == 5
	LS_Instance = input.instanceID;
#endif
	if (!front)
	{
		input.normalWS = -input.normalWS;
	}
	LightingContext context = GetLightingContext(input.positionWS, input.normalWS, input.position.xy);
	context.lightmapUV = input.lightmapUV;
	float4 surface = LS_SURFACE(input, context);
#ifndef LS_DISABLE_POLYX
	LS_RevealWall(input.position);
#endif
#if LS_PASS == 1
	// Fragment coverage comes from the surface. The rasterizer writes depth.
	return;
#elif LS_PASS == 2
	return LS_Motion(input.currentClip, input.previousClip);
#elif LS_PASS == 3
	return SelectionMask(input.position.z);
#elif LS_PASS == 4
	return CaptureMask(context.normalWS, surface.a);
#else
	return LS_SurfaceOutput(context, input.position, surface);
#endif
}
