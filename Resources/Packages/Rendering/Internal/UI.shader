Shader "Lightsteam/UI"
{
	Cull Off
	ZWrite Off
	HLSLPROGRAM
	#pragma vertex vert
	#pragma fragment frag
	Texture2D atlas;
	SamplerState sampler_atlas;
	struct Input
	{
		float3 position : POSITION;
		float3 data : NORMAL;
		float2 uv : TEXCOORD0;
	};
	struct Output
	{
		float4 position : SV_POSITION;
		float4 color : COLOR0;
		float2 uv : TEXCOORD0;
		float sdf : TEXCOORD1;
	};
	Output vert(Input v)
	{
		Output o;
		o.position = float4(v.position, v.data.x);
		uint rgb = uint(v.data.z);
		float3 c = float3(rgb >> 16, (rgb >> 8) & 255, rgb & 255) / 255.0;
		o.color = float4(lerp(c / 12.92, pow((c + 0.055) / 1.055, 2.4), step(0.04045, c)), abs(v.data.y));
		o.sdf = v.data.y < 0 ? 1 : 0;
		o.uv = v.uv;
		return o;
	}
	float4 frag(Output i) : SV_Target
	{
		float4 sampleColor = atlas.Sample(sampler_atlas, i.uv);
		float edge = max(fwidth(sampleColor.a), 0.003);
		if (i.sdf > 0.5)
			sampleColor.a = smoothstep(0.5 - edge, 0.5 + edge, sampleColor.a);
		return i.color * sampleColor;
	}
	ENDHLSL
}
