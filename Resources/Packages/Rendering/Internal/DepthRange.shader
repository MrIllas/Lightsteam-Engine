Shader "Lightsteam/Depth Range"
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
	float4 frag(float4 position : SV_Position) : SV_Target
	{
		uint w, h;
		LS_OpaqueDepth.GetDimensions(w, h);
		int2 cell = int2(position.xy);
		int offset = int(LS_SceneInputs.w);
		if (cell.y < offset) return LS_DepthRange.Load(int3(cell, 0));
		int2 start = (cell - int2(0, offset)) * 4;
		if (offset > 0)
		{
			int2 extent = int2(LS_Detail.z, offset - int(LS_Detail.x));
			if (any(start >= extent)) return 0;
			float2 bounds = float2(65504, 0);
			[unroll] for (int j = 0; j < 16; ++j)
			{
				int2 sampleAt = min(start + int2(j % 4, j / 4), extent - 1);
				sampleAt.y += int(LS_Detail.x);
				float2 range = LS_DepthRange.Load(int3(sampleAt, 0)).rg;
				bounds.x = min(bounds.x, range.x);
				bounds.y = max(bounds.y, range.y);
			}
			return float4(bounds, 0, 1);
		}
		if (start.y >= h) return 0;
		float low = 65504;
		float high = 0;
		[unroll] for (int i = 0; i < 16; ++i)
		{
			int2 pixel = min(start + int2(i % 4, i / 4), int2(w, h) - 1);
			float eye = LinearEyeDepth(LS_OpaqueDepth.Load(int3(pixel, 0)));
			low = min(low, eye);
			high = max(high, eye);
		}
		return float4(low, min(high, 65504), 0, 1);
	}
	ENDHLSL
}
