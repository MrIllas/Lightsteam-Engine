Shader "Lightsteam/Error"
{
	HLSLPROGRAM
	#pragma vertex vert
	#pragma fragment frag
	#include "Lightsteam.hlsl"

	float4 vert(float3 position : POSITION) : SV_POSITION
	{
		return ObjectToClipPos(position);
	}

	float4 frag() : SV_Target
	{
		return float4(1, 0, 1, 1);
	}
	ENDHLSL
}
