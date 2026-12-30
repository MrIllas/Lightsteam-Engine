Shader "Lightsteam/Outline"
{
	HLSLPROGRAM
	#pragma vertex vert
	#pragma fragment frag

	Texture2D selectionMask;
	float outlineOpacity;
	float4 vert(float3 position : POSITION) : SV_Position
	{
		return float4(position, 1);
	}

	float4 frag(float4 position : SV_Position, out float depth : SV_Depth) : SV_Target
	{
		int2 p = int2(position.xy);
		float4 center = selectionMask.Load(int3(p, 0));
		float id = center.r - center.g;
		if (abs(id) < 0.25) discard;
		float edge = 0;
		const int2 offsets[4] = {int2(-2, 0), int2(2, 0), int2(0, -2), int2(0, 2)};
		for (int i = 0; i < 4; ++i)
		{
			float2 adjacent = selectionMask.Load(int3(p + offsets[i], 0)).rg;
			edge = max(edge, abs(id - (adjacent.x - adjacent.y)));
		}
		if (edge < 0.25) discard;
		depth = saturate(center.a + center.b / 255 - 0.000025);
		float3 tint = id > 0 ? float3(1, 0.32, 0.018) : float3(0.04, 0.33, 1);
		if (id > 0 && id < 0.75) tint = float3(0.85, 0.88, 0.92);
		return float4(tint, outlineOpacity);
	}
	ENDHLSL
}
