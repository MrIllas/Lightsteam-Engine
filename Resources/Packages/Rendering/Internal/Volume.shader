Shader "Lightsteam/Volume"
{
	Cull Off
	ZWrite Off
	HLSLPROGRAM
	#pragma vertex vert
	#pragma fragment frag
	#pragma lighting
	#include "Lightsteam.hlsl"

	float4 vert(float3 position : POSITION) : SV_POSITION
	{
		return float4(position.xy, 0, 1);
	}

	float4 frag(float4 position : SV_POSITION) : SV_Target
	{
		float2 uv = GetScreenUV(position.xy);
		float depth = SampleSceneDepth(uv);
		float3 endWS = ReconstructWorldPosition(uv, min(depth, .999999));
		float4 medium = IntegrateMedium(endWS, position.xy, depth >= 1);
		return float4(LS_EncodeRadiance(medium.rgb), medium.a);
	}
	ENDHLSL
}
