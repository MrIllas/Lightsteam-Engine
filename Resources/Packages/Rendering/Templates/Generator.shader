Shader "Custom/NewShader"
{
	HLSLPROGRAM
	#pragma generate Generate

	float4 Generate(float2 uv, float time, float parameter)
	{
		float radius = length(uv - 0.5);
		float wave = 0.5 + 0.5 * cos(radius * 40 - time * 3 + parameter);
		return float4(lerp(float3(0.01, 0.03, 0.12), float3(0.1, 0.65, 0.8), wave), 1);
	}
	ENDHLSL
}
