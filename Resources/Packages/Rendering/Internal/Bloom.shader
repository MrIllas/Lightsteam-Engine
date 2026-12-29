Shader "Lightsteam/Bloom"
{
	Cull Off
	ZWrite Off
	HLSLPROGRAM
	#pragma vertex vert
	#pragma fragment frag

	Texture2D source;
	SamplerState sampler_source;
	float4 filterParams; // Source texel size, bright threshold (-1 after prefilter), scatter

	struct Varyings
	{
		float4 position : SV_Position;
		float2 uv : TEXCOORD0;
	};

	Varyings vert(float3 position : POSITION)
	{
		Varyings output;
		output.position = float4(position.xy, 0, 1);
		output.uv = position.xy * .5 + .5;
		return output;
	}

	float3 ReadBloom(float2 uv)
	{
		float3 color = max(0, source.SampleLevel(sampler_source, uv, 0).rgb);
		float threshold = filterParams.z;
		if (threshold < 0) return color;
		float intensity = dot(color, float3(.2126, .7152, .0722));
		float knee = max(.0001, threshold * .35);
		float soft = clamp(intensity - threshold + knee, 0, 2 * knee);
		float bright = max(soft * soft / (4 * knee), intensity - threshold);
		return color * (bright / max(.0001, intensity));
	}

	float4 frag(Varyings input) : SV_Target
	{
		float2 stepUV = .5 * filterParams.xy;
		float3 sum = ReadBloom(input.uv - stepUV) + ReadBloom(input.uv + stepUV);
		sum += ReadBloom(input.uv + float2(stepUV.x, -stepUV.y));
		sum += ReadBloom(input.uv + float2(-stepUV.x, stepUV.y));
		return float4(.25 * sum, filterParams.w);
	}
	ENDHLSL
}
