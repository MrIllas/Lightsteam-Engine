#pragma once
#include <string>

namespace InEngineShaders
{
	inline const std::string splat = R"(Shader "Lightsteam/TexelSplat"
{
	Cull Off
	HLSLPROGRAM
	#pragma lighting
	#pragma vertex vert
	#pragma fragment frag
	#include "Lightsteam.hlsl"

	Texture2D atlasColor;
	Texture2D atlasDepth;
	Texture2D eyeDepth;
	Texture2D eyeColor;
	float4 probeOrigin;
	float4 probeClip;

	struct Varyings
	{
		float4 position : SV_Position;
		nointerpolation float2 pixel : TEXCOORD0;
		nointerpolation float4 center : TEXCOORD1;
	};

	float AxisDepth(float hardwareDepth)
	{
		return probeClip.x * probeClip.y / (probeClip.y - hardwareDepth * (probeClip.y - probeClip.x));
	}

	float3 FaceDirection(uint face, float2 uv)
	{
		if (face == 0) return float3(1, uv.y, uv.x);
		if (face == 1) return float3(-1, uv.y, -uv.x);
		if (face == 2) return float3(-uv.x, 1, -uv.y);
		if (face == 3) return float3(-uv.x, -1, uv.y);
		if (face == 4) return float3(-uv.x, uv.y, 1);
		return float3(uv.x, uv.y, -1);
	}

	// Expand only towards a valid neighbor on the same surface. Do not inflate
	// silhouettes to cover disocclusions. Adjacent faces meet at the face edge.
	float Extend(int2 pixel, int2 within, int2 step, int size, float depth)
	{
		int2 other = within + step;
		if (any(other < 0) || any(other >= size)) return 0;
		float z = atlasDepth.Load(int3(pixel + step, 0)).r;
		float change = abs(AxisDepth(z) - depth) / depth;
		if (z >= 1 || change > 6.0 / size) return 0;
		return min(0.125, probeClip.z * change * size / depth);
	}

	Varyings vert(float3 corner : POSITION, uint index : SV_InstanceID)
	{
		uint size = uint(probeOrigin.w);
		uint face = index / (size * size);
		uint2 within = uint2(index % size, (index / size) % size);
		uint2 pixel = within + uint2(face % 3, face / 3) * size;
		float z = atlasDepth.Load(int3(pixel, 0)).r;
		Varyings output;
		output.pixel = float2(pixel);
		output.center = 0;
		output.position = float4(2, 2, 2, 1);
		if (z < 1)
		{
			float d = AxisDepth(z);
			float2 expansion = float2(Extend(pixel, within, int2(corner.x, 0), size, d),
				Extend(pixel, within, int2(0, corner.y), size, d));
			float2 center = (float2(within) + 0.5) * (2.0 / size) - 1;
			output.center = WorldToClipPos(probeOrigin.xyz + FaceDirection(face, center) * d);
			float2 uv = center + corner.xy * (0.5 + expansion) * (2.0 / size);
			float3 world = probeOrigin.xyz + FaceDirection(face, uv) * d;
			output.position = WorldToClipPos(world);
		}
		return output;
	}

	float4 frag(Varyings input, out float depth : SV_Depth) : SV_Target
	{
		depth = input.position.z;
		if (probeClip.w > 0)
		{
			float reference = eyeDepth.Load(int3(GetLogicalPixel(input.position.xy), 0)).r;
			if (reference >= 1) discard;
			float distance = LinearEyeDepth(reference);
			if (abs(LinearEyeDepth(depth) - distance) > distance * 0.001) discard;
			// A patch has a single color, sampled at its projected texel center.
			// Leave disocclusions to raster repair if that center is hidden.
			if (input.center.w <= 0) discard;
			float3 center = input.center.xyz / input.center.w;
			float2 uv = center.xy * 0.5 + 0.5;
			if (any(uv < 0) || any(uv >= 1) || center.z < 0 || center.z >= 1) discard;
			int2 samplePixel = int2(uv * _ScreenParams.xy);
			float z = eyeDepth.Load(int3(samplePixel, 0)).r;
			if (z >= 1 || abs(LinearEyeDepth(z) - LinearEyeDepth(center.z)) > distance * 0.001) discard;
			// A conventional draw with LESS fills holes without replacing valid
			// texels. Keep the actual eye depth for actors and later camera layers.
			depth = reference;
			return eyeColor.Load(int3(samplePixel, 0));
		}
		return atlasColor.Load(int3(input.pixel, 0));
	}
	ENDHLSL
}
)";
}
