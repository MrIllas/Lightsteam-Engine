Shader "Custom/KilnGlaze"
{
	Properties
	{
		[BaseColor] clay ("Clay", Color) = (0.94, 0.87, 0.75, 1)
		[Roughness] glazeWidth ("Roughness", Range(0.08, 1)) = 0.21
		rings ("Rings", Range(2, 14)) = 6
	}

	HLSLPROGRAM
	#pragma mesh
	#pragma bounds 0
	#pragma vertex Shape
	#pragma fragment Glaze
	#pragma raySurface GlazeHit
	#include "Lightsteam.hlsl"

	float4 clay;
	float glazeWidth, rings;

	struct Varyings
	{
		float4 position : SV_Position;
		float3 world : TEXCOORD0;
		float3 normal : TEXCOORD1;
		float2 uv : TEXCOORD2;
		float2 lightmapUV : TEXCOORD3;
	};

	Varyings Shape(SurfaceVertex vertex, uint vertexID, float time)
	{
		Varyings output;
		output.world = ObjectToWorldPos(vertex.position);
		output.position = WorldToClipPos(output.world);
		output.normal = ObjectToWorldNormal(vertex.normal);
		output.uv = vertex.uv;
		output.lightmapUV = GetLightmapUV(vertex.uv, vertex.uv1, vertexID);
		return output;
	}

	float3 Pattern(float2 uv)
	{
		float curl = 0.18 * sin(uv.x * 37.6991 + 8 * uv.y);
		float band = cos(6.2831853 * (rings * uv.y + curl));
		float3 enamel = lerp(float3(0.014, 0.07, 0.23), float3(0.04, 0.57, 0.7), smoothstep(-1, 0, band));
		return lerp(enamel, float3(1, 1, 1), smoothstep(0, 0.18, band));
	}

	void GlazeHit(SurfaceVertex vertex, inout RaySurface surface)
	{
		surface.tint.rgb *= Pattern(vertex.uv);
	}

	float4 Glaze(Varyings input)
	{
		LightingContext context = GetLightingContext(input.world, input.normal, input.position.xy);
		context.lightmapUV = input.lightmapUV;
		PBRSurface finish = DefaultPBRSurface(clay.rgb * Pattern(input.uv));
		finish.roughness = glazeWidth;
		return float4(ShadePBR(context, finish), 1);
	}
	ENDHLSL
}
