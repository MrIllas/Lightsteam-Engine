Shader "Lightsteam/Debug"
{
	HLSLPROGRAM
	#pragma vertex vert
	#pragma fragment frag
	#include "Lightsteam.hlsl"

	float4 vert(float3 position : POSITION) : SV_POSITION
	{
		return ObjectToClipPos(position);
	}

	float4 lineColor;
	float4 frag() : SV_Target
	{
		return lineColor;
	}
	ENDHLSL
}
