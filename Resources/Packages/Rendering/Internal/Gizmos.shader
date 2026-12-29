Shader "Lightsteam/Gizmos"
{
	Cull Off
	ZWrite Off

	HLSLPROGRAM
	#pragma vertex vert
	#pragma fragment frag

	float useMesh;
	float4 meshColor;
	float4x4 clipTransform;

	struct Attributes
	{
		float3 position : POSITION;
		float3 color : NORMAL;
		float2 alphaW : TEXCOORD0;
	};

	struct Varyings
	{
		float4 position : SV_POSITION;
		float4 color : COLOR0;
	};

	float3 ToLinear(float3 color)
	{
		return lerp(color / 12.92, pow(max((color + 0.055) / 1.055, 0), 2.4), step(0.04045, color));
	}

	Varyings vert(Attributes input)
	{
		Varyings output;
		if (useMesh > 0.5)
		{
			output.position = mul(clipTransform, float4(input.position, 1));
			output.color = meshColor;
		}
		else
		{
			output.position = float4(input.position, input.alphaW.y);
			output.color = float4(input.color, input.alphaW.x);
		}
		output.color.rgb = ToLinear(output.color.rgb);
		// Gizmo clipping works with a depth range from -w to w.
		output.position.z = (output.position.z + output.position.w) * 0.5;
		return output;
	}

	float4 frag(Varyings input) : SV_Target
	{
		return input.color;
	}
	ENDHLSL
}
