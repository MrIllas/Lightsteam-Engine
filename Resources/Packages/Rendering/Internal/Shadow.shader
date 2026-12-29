Shader "Lightsteam/Shadow"
{
	HLSLPROGRAM
	#pragma vertex vert
	#pragma fragment frag
	#include "Lightsteam.hlsl"

	float4 vert(float3 position : POSITION) : SV_Position
	{
		return ObjectToClipPos(position);
	}

	void frag()
	{
	}
	ENDHLSL
}
