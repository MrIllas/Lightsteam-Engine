Shader "Lightsteam/Occlusion"
{
	Cull Off
	ZWrite Off
	HLSLPROGRAM
	#pragma vertex vert
	#pragma fragment frag
	#pragma lighting
	#include "Lightsteam.hlsl"

	float4 vert(float3 position : POSITION) : SV_Position
	{
		return float4(position.xy, 0, 1);
	}

	float3 Slope(int2 pixel, int2 stepXY, int2 size, float depth, float3 center)
	{
		// Choose the side nearest in depth to avoid normals spanning a silhouette.
		int2 a = max(pixel - stepXY, 0);
		int2 b = min(pixel + stepXY, size - 1);
		float za = LS_OcclusionDepth.Load(int3(a, 0)).x;
		float zb = LS_OcclusionDepth.Load(int3(b, 0)).x;
		bool left = any(a != pixel) && (all(b == pixel) || abs(za - depth) < abs(zb - depth));
		float z = left ? za : zb;
		float2 uv = ((left ? a : b) + .5) / size;
		float3 delta = ReconstructWorldPosition(uv, z < 1 ? z : depth) - center;
		return left ? -delta : delta;
	}

	float4 frag(float4 position : SV_Position) : SV_Target
	{
		uint w, h;
		LS_OcclusionDepth.GetDimensions(w, h);
		int2 size = int2(w, h);
		int2 pixel = min(int2(position.xy / LS_Raster.zw * size), size - 1);
		float depth = LS_OcclusionDepth.Load(int3(pixel, 0)).x;
		if (depth >= 1) return float4(1, 0, 0, 0);
		float2 uv = (pixel + .5) / size;
		float3 center = ReconstructWorldPosition(uv, depth);
		float3 dx = Slope(pixel, int2(1, 0), size, depth, center);
		float3 dy = Slope(pixel, int2(0, 1), size, depth, center);
		float3 normalWS = LS_Unit(cross(dx, dy));
		if (dot(normalWS, GetViewDirectionWS(center)) < 0) normalWS = -normalWS;
		float eye = LinearEyeDepth(depth);
		float visibility = LS_ComputeOcclusion(uv, center, normalWS, eye, size);
		return float4(visibility, min(eye, 65504), LS_ContactVisibility(center, normalWS), 0);
	}
	ENDHLSL
}
