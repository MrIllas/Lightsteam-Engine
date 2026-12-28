Shader "Reference/Bands"
{
	Properties
	{
		_BaseColor ("Color", Color) = (1,1,1,1)
		_Cel ("Cel", Float) = 0
	}
	SubShader
	{
		Tags { "RenderPipeline"="UniversalPipeline" }
		Pass
		{
			HLSLPROGRAM
			#pragma vertex Vertex
			#pragma fragment Fragment
			#include "Packages/com.unity.render-pipelines.universal/ShaderLibrary/Lighting.hlsl"

			CBUFFER_START(UnityPerMaterial)
				float4 _BaseColor;
				float _Cel;
			CBUFFER_END

			struct Output
			{
				float4 position : SV_Position;
				float3 normalWS : TEXCOORD0;
				float3 positionWS : TEXCOORD1;
			};

			Output Vertex(float3 position : POSITION, float3 normal : NORMAL)
			{
				Output output;
				output.position = TransformObjectToHClip(position);
				output.positionWS = TransformObjectToWorld(position);
				output.normalWS = TransformObjectToWorldNormal(normal);
				return output;
			}

			float4 Fragment(Output input) : SV_Target
			{
				float3 normal = normalize(input.normalWS);
				if (_Cel < .5)
					return float4(_BaseColor.rgb * lerp(.26, .88, step(.35, normal.y)), _BaseColor.a);
				Light sun = GetMainLight();
				float3 view = GetWorldSpaceNormalizeViewDir(input.positionWS);
				float band = round(saturate(dot(normal, sun.direction)) * 3) / 3;
				float rim = .15 * pow(1 - saturate(dot(normal, view)), 3);
				float3 direct = sun.color * PI * band;
				return float4(_BaseColor.rgb * (direct + SampleSH(normal) + rim), _BaseColor.a);
			}
			ENDHLSL
		}
		UsePass "Universal Render Pipeline/Lit/ShadowCaster"
	}
}
