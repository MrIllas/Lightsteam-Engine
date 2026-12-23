#pragma once
#include <string>

// HLSL that ships inside the editor. Players receive the compiled results.
namespace InEngineShaders
{
	// The Lightsteam.hlsl include. Its buffers match ViewData and ObjectData in Graphics.h.
	inline const std::string library = R"(#ifndef LIGHTSTEAM_INCLUDED
#define LIGHTSTEAM_INCLUDED

struct LightsteamLightData
{
	float4 position;
	float4 direction;
	float4 color;
	float4 spot;
};

[[vk::binding(0, 0)]] cbuffer LightsteamView
{
	float4x4 LS_MATRIX_V;
	float4x4 LS_MATRIX_P;
	float4x4 LS_MATRIX_VP;
	float4 _Time; // t / 20, t, t * 2, t * 3
	float4 LS_CameraPosition;
	float4 _ScreenParams; // width, height, 1 + 1 / width, 1 + 1 / height
	float4 LS_Ambient;
	uint4 LS_LightCount;
	LightsteamLightData LS_Lights[32];
};

[[vk::binding(0, 2)]] cbuffer LightsteamObject
{
	float4x4 LS_ObjectToWorld;
	float4x4 LS_WorldToObject;
};

#define _WorldSpaceCameraPos (LS_CameraPosition.xyz)

float3 ObjectToWorldPos(float3 position)
{
	return mul(LS_ObjectToWorld, float4(position, 1)).xyz;
}

float4 WorldToClipPos(float3 position)
{
	return mul(LS_MATRIX_VP, float4(position, 1));
}

float4 ObjectToClipPos(float3 position)
{
	return WorldToClipPos(ObjectToWorldPos(position));
}

float3 ObjectToWorldDir(float3 direction)
{
	return normalize(mul((float3x3)LS_ObjectToWorld, direction));
}

float3 ObjectToWorldNormal(float3 normal)
{
	return normalize(mul(normal, (float3x3)LS_WorldToObject));
}

float3 WorldSpaceViewDir(float3 position)
{
	return normalize(_WorldSpaceCameraPos - position);
}

struct Light
{
	float3 direction; // Points toward the light.
	float3 color; // Includes intensity, distance and cone falloff.
};

int GetLightCount()
{
	return (int)LS_LightCount.x;
}

float3 GetAmbientLight()
{
	return LS_Ambient.rgb;
}

Light GetLight(int index, float3 position)
{
	LightsteamLightData data = LS_Lights[index];
	Light light;
	light.direction = -data.direction.xyz;
	light.color = data.color.rgb;
	if (data.position.w > 0)
	{
		float3 offset = data.position.xyz - position;
		float squared = max(dot(offset, offset), 0.0001);
		light.direction = offset / sqrt(squared);
		float ratio = squared / (data.color.w * data.color.w);
		float fade = saturate(1 - ratio * ratio);
		float cone = saturate(dot(-light.direction, data.direction.xyz) * data.spot.x + data.spot.y);
		light.color *= fade * fade * cone * cone / squared;
	}
	return light;
}

// Diffuse light from every light plus the scene ambient color.
float3 ShadeDiffuse(float3 position, float3 normal)
{
	float3 total = GetAmbientLight();
	for (int i = 0; i < GetLightCount(); i++)
	{
		Light light = GetLight(i, position);
		total += light.color * saturate(dot(normal, light.direction));
	}
	return total;
}

// Blinn-Phong highlights from every light. Smoothness goes from 0 to 1.
float3 ShadeSpecular(float3 position, float3 normal, float smoothness)
{
	float3 view = WorldSpaceViewDir(position);
	float power = exp2(1 + 10 * smoothness);
	float3 total = 0;
	for (int i = 0; i < GetLightCount(); i++)
	{
		Light light = GetLight(i, position);
		float facing = saturate(dot(normal, light.direction));
		float highlight = saturate(dot(normal, normalize(light.direction + view)));
		total += light.color * facing * pow(max(highlight, 0.0001), power);
	}
	return total;
}

#endif
)";

	inline const std::string lit = R"(Shader "Lightsteam/Lit"
{
	Properties
	{
		color ("Color", Color) = (1, 1, 1, 1)
		albedo ("Albedo", 2D) = "white"
		specular ("Specular", Range(0, 1)) = 0.1
		smoothness ("Smoothness", Range(0, 1)) = 0.5
		emission ("Emission", Color) = (0, 0, 0, 1)
	}

	HLSLPROGRAM
	#pragma vertex vert
	#pragma fragment frag
	#include "Lightsteam.hlsl"

	float4 color;
	float specular;
	float smoothness;
	float4 emission;
	Texture2D albedo;
	SamplerState sampler_albedo;

	struct Attributes
	{
		float3 position : POSITION;
		float3 normal : NORMAL;
		float2 uv : TEXCOORD0;
	};

	struct Varyings
	{
		float4 position : SV_POSITION;
		float2 uv : TEXCOORD0;
		float3 normal : TEXCOORD1;
		float3 world : TEXCOORD2;
	};

	Varyings vert(Attributes input)
	{
		Varyings output;
		output.world = ObjectToWorldPos(input.position);
		output.position = WorldToClipPos(output.world);
		output.normal = ObjectToWorldNormal(input.normal);
		output.uv = input.uv;
		return output;
	}

	float4 frag(Varyings input) : SV_Target
	{
		float3 normal = normalize(input.normal);
		float4 surface = albedo.Sample(sampler_albedo, input.uv) * color;
		float3 light = surface.rgb * ShadeDiffuse(input.world, normal);
		light += specular * ShadeSpecular(input.world, normal, smoothness);
		return float4(light + emission.rgb, surface.a);
	}
	ENDHLSL
}
)";

	inline const std::string unlit = R"(Shader "Lightsteam/Unlit"
{
	Properties
	{
		color ("Color", Color) = (1, 1, 1, 1)
		albedo ("Albedo", 2D) = "white"
	}

	HLSLPROGRAM
	#pragma vertex vert
	#pragma fragment frag
	#include "Lightsteam.hlsl"

	float4 color;
	Texture2D albedo;
	SamplerState sampler_albedo;

	struct Attributes
	{
		float3 position : POSITION;
		float2 uv : TEXCOORD0;
	};

	struct Varyings
	{
		float4 position : SV_POSITION;
		float2 uv : TEXCOORD0;
	};

	Varyings vert(Attributes input)
	{
		Varyings output;
		output.position = ObjectToClipPos(input.position);
		output.uv = input.uv;
		return output;
	}

	float4 frag(Varyings input) : SV_Target
	{
		return albedo.Sample(sampler_albedo, input.uv) * color;
	}
	ENDHLSL
}
)";

	// Replaces a material or shader that is missing or does not compile.
	inline const std::string error = R"(Shader "Lightsteam/Error"
{
	HLSLPROGRAM
	#pragma vertex vert
	#pragma fragment frag
	#include "Lightsteam.hlsl"

	float4 vert(float3 position : POSITION) : SV_POSITION
	{
		return ObjectToClipPos(position);
	}

	float4 frag() : SV_Target
	{
		return float4(1, 0, 1, 1);
	}
	ENDHLSL
}
)";

	// Normals and bounding boxes in the Scene view.
	inline const std::string debug = R"(Shader "Lightsteam/Debug"
{
	HLSLPROGRAM
	#pragma vertex vert
	#pragma fragment frag
	#include "Lightsteam.hlsl"

	float4 vert(float3 position : POSITION) : SV_POSITION
	{
		return ObjectToClipPos(position);
	}

	float4 frag() : SV_Target
	{
		return float4(1, 0, 0, 1);
	}
	ENDHLSL
}
)";

	// Lines arrive in clip space with their color in the normal. The first texture
	// coordinate holds alpha and the second holds w. Gizmo colors are sRGB.
	inline const std::string gizmos = R"(Shader "Lightsteam/Gizmos"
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
)";

	inline const std::string newShaderTextFile = R"(Shader "Custom/NewShader"
{
	Properties
	{
		tint ("Tint", Color) = (1, 1, 1, 1)
		albedo ("Albedo", 2D) = "white"
	}

	HLSLPROGRAM
	#pragma vertex vert
	#pragma fragment frag
	#include "Lightsteam.hlsl"

	float4 tint;
	Texture2D albedo;
	SamplerState sampler_albedo;

	struct Attributes
	{
		float3 position : POSITION;
		float3 normal : NORMAL;
		float2 uv : TEXCOORD0;
	};

	struct Varyings
	{
		float4 position : SV_POSITION;
		float2 uv : TEXCOORD0;
		float3 normal : TEXCOORD1;
		float3 world : TEXCOORD2;
	};

	Varyings vert(Attributes input)
	{
		Varyings output;
		output.world = ObjectToWorldPos(input.position);
		output.position = WorldToClipPos(output.world);
		output.normal = ObjectToWorldNormal(input.normal);
		output.uv = input.uv;
		return output;
	}

	float4 frag(Varyings input) : SV_Target
	{
		float4 surface = albedo.Sample(sampler_albedo, input.uv) * tint;
		surface.rgb *= ShadeDiffuse(input.world, normalize(input.normal));
		return surface;
	}
	ENDHLSL
}
)";
}
