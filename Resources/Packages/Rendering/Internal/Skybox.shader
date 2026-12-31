Shader "Lightsteam/Skybox"
{
	Cull Off
	HLSLPROGRAM
	#pragma vertex vert
	#pragma fragment frag


#include "ShaderLibrary/Atmosphere.hlsl"

	float4 across, vertical, forwardRay, skyTint, skyParams, sunRay, sunColor, atmosphereParams;
	float4 skyOrigin, cloudLayer;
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
		float cloudTransmission = 1;
		if (any(atmosphereParams.xy > 0))
			rgb = LS_SkyRadiance(rgb, normalize(input.ray), sunRay.xyz, sunColor.rgb, atmosphereParams, 0,
				skyOrigin.xyz, cloudLayer, cloudTransmission);
		if (sunRay.w > 0)
		{
			float cosine = saturate(dot(normalize(input.ray), sunRay.xyz));
			float width = max(fwidth(cosine), 1e-6);
			float disk = smoothstep(.99995 - width, .99995 + width, cosine);
			float visible = 1;
			if (atmosphereParams.x > 0) visible = smoothstep(-.02, .02, sunRay.y);
			visible *= cloudTransmission;
			float3 glow = sunRay.w > 1 ? LS_SunGlow(normalize(input.ray), sunRay.xyz, sunColor.rgb, 0) :
				sunColor.rgb * (.08 * pow(cosine, 22));
			rgb += visible * (sunColor.rgb * (disk * 7 + .45 * pow(cosine, 450)) + glow);
		}
		return float4(min(rgb * skyTint.rgb, 65504), 1);
	}
	ENDHLSL
}
