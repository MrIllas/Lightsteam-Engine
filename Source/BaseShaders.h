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

	inline const std::string grid = R"(Shader "Lightsteam/Grid"
{
	HLSLPROGRAM
	#pragma vertex vert
	#pragma fragment frag
	#include "Lightsteam.hlsl"

	float4 gridOrigin, gridU, gridV, gridStyle, colorU, colorV;

	struct GridPoint
	{
		float4 position : SV_Position;
		float2 coordinates : TEXCOORD0;
	};

	GridPoint vert(float3 position : POSITION)
	{
		GridPoint gridPoint;
		gridPoint.coordinates = position.xy * gridOrigin.w + float2(gridU.w, gridV.w);
		float3 world = gridOrigin.xyz + gridU.xyz * gridPoint.coordinates.x + gridV.xyz * gridPoint.coordinates.y;
		gridPoint.position = WorldToClipPos(world);
		return gridPoint;
	}

	float Coverage(float2 position, float2 footprint, float spacing)
	{
		float2 distance = abs(frac(position / spacing + 0.5) - 0.5) * spacing;
		float2 lines = saturate(1 - distance / footprint);
		return max(lines.x, lines.y);
	}

	float4 frag(GridPoint gridPoint) : SV_Target
	{
		float2 p = gridPoint.coordinates;
		float2 width = max(fwidth(p), 0.00001);
		float pixels = max(width.x, width.y);
		float level = max(0, log10(10 * pixels / gridStyle.x));
		float stepSize = gridStyle.x * pow(10, floor(level));
		float minor = Coverage(p, width, stepSize);
		float major = Coverage(p, width, stepSize * 10);
		float coarse = Coverage(p, width, stepSize * 100);
		float strength = lerp(0.42 * minor + 0.58 * major, 0.42 * major + 0.58 * coarse, frac(level));
		float2 axis = saturate(1.5 - abs(p) / width);
		float3 color = lerp(float3(0.045, 0.053, 0.065), colorU.rgb, axis.y);
		color = lerp(color, colorV.rgb, axis.x);
		float fade = 1 - smoothstep(0.08, 0.52, length(p - float2(gridU.w, gridV.w)) / gridStyle.z);
		return float4(color, gridStyle.y * fade * max(strength, max(axis.x, axis.y)));
	}
	ENDHLSL
}
)";

	inline const std::string selection = R"(Shader "Lightsteam/Selection"
{
	HLSLPROGRAM
	#pragma vertex vert
	#pragma fragment frag
	#include "Lightsteam.hlsl"

	float primary;

	float4 vert(float3 position : POSITION) : SV_Position
	{
		return ObjectToClipPos(position);
	}

	float4 frag(float4 position : SV_Position) : SV_Target
	{
		float depth = position.z * 255;
		return float4(primary, 1 - primary, frac(depth), floor(depth) / 255);
	}
	ENDHLSL
}
)";

	inline const std::string outline = R"(Shader "Lightsteam/Outline"
{
	HLSLPROGRAM
	#pragma vertex vert
	#pragma fragment frag

	Texture2D selectionMask;
	float outlineOpacity;
	float4 vert(float3 position : POSITION) : SV_Position
	{
		return float4(position, 1);
	}

	float4 frag(float4 position : SV_Position, out float depth : SV_Depth) : SV_Target
	{
		int2 p = int2(position.xy);
		float4 center = selectionMask.Load(int3(p, 0));
		float id = center.r - center.g;
		if (abs(id) < 0.5) discard;
		float edge = 0;
		const int2 offsets[4] = {int2(-2, 0), int2(2, 0), int2(0, -2), int2(0, 2)};
		for (int i = 0; i < 4; ++i)
		{
			float2 adjacent = selectionMask.Load(int3(p + offsets[i], 0)).rg;
			edge = max(edge, abs(id - (adjacent.x - adjacent.y)));
		}
		if (edge < 0.5) discard;
		depth = saturate(center.a + center.b / 255 - 0.000025);
		float3 tint = id > 0 ? float3(1, 0.32, 0.018) : float3(0.04, 0.33, 1);
		return float4(tint, outlineOpacity);
	}
	ENDHLSL
}
)";

	// A camera with identity rotation looks toward the front face along -Z.
	inline const std::string skybox = R"(Shader "Lightsteam/Skybox"
{
	Cull Off
	HLSLPROGRAM
	#pragma vertex vert
	#pragma fragment frag

	float4 across, vertical, forwardRay, skyTint, skyParams;
	Texture2D panorama, frontFace, backFace, leftFace, rightFace, topFace, bottomFace;
	SamplerState sampler_panorama, sampler_frontFace, sampler_backFace, sampler_leftFace;
	SamplerState sampler_rightFace, sampler_topFace, sampler_bottomFace;

	struct SkyVertex
	{
		float4 position : SV_POSITION;
		float3 ray : TEXCOORD0;
	};

	SkyVertex vert(float3 position : POSITION)
	{
		SkyVertex result;
		result.position = float4(position.xy, 0, 1);
		result.ray = forwardRay.xyz + position.x * across.xyz + position.y * vertical.xyz;
		return result;
	}

	float4 frag(SkyVertex input) : SV_Target
	{
		float3 d = normalize(input.ray);
		d.z = -d.z;
		d.xz = float2(dot(d.xz, skyParams.xy), dot(d.xz, float2(-skyParams.y, skyParams.x)));
		float3 a = abs(d);
		float3 rgb;
		if (skyParams.z == 0)
		{
			float2 uv = float2(atan2(d.x, d.z) / 6.2831853, asin(clamp(d.y, -1, 1)) / 3.14159265) + .5;
			rgb = panorama.SampleLevel(sampler_panorama, uv, 0).rgb;
		}
		else if (a.z >= max(a.x, a.y))
		{
			float2 uv = float2(d.x * sign(d.z), d.y) * (.5 / a.z) + .5;
			rgb = d.z >= 0 ? frontFace.SampleLevel(sampler_frontFace, uv, 0).rgb : backFace.SampleLevel(sampler_backFace, uv, 0).rgb;
		}
		else if (a.x >= a.y)
		{
			float2 uv = float2(-d.z * sign(d.x), d.y) * (.5 / a.x) + .5;
			rgb = d.x >= 0 ? rightFace.SampleLevel(sampler_rightFace, uv, 0).rgb : leftFace.SampleLevel(sampler_leftFace, uv, 0).rgb;
		}
		else
		{
			float2 uv = float2(d.x, -d.z * sign(d.y)) * (.5 / a.y) + .5;
			rgb = d.y >= 0 ? topFace.SampleLevel(sampler_topFace, uv, 0).rgb : bottomFace.SampleLevel(sampler_bottomFace, uv, 0).rgb;
		}
		return float4(rgb * skyTint.rgb, 1);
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

	float4 lineColor;
	float4 frag() : SV_Target
	{
		return lineColor;
	}
	ENDHLSL
}
)";

	// Vertices arrive in clip space. The normal holds w, alpha and the packed sRGB color.
	// A negative alpha marks distance field text.
	inline const std::string ui = R"(Shader "Lightsteam/UI"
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
})";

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
