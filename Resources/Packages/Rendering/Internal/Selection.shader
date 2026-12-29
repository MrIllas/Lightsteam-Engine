Shader "Lightsteam/Selection"
{
	HLSLPROGRAM
	#pragma vertex vert
	#pragma fragment frag
	#include "Lightsteam.hlsl"

	float primary;

	float4 vert(float3 position : POSITION, float3 normal : NORMAL, out float3 normalWS : TEXCOORD0) : SV_Position
	{
		normalWS = mul(normal, (float3x3)LS_WorldToObject);
		return ObjectToClipPos(position);
	}

	float4 frag(float4 position : SV_Position, float3 normalWS : TEXCOORD0) : SV_Target
	{
		if (LS_Style.z > 0) return LS_InkMask(normalWS);
		return LS_SelectionMask(position.z, primary);
	}
	ENDHLSL
}
