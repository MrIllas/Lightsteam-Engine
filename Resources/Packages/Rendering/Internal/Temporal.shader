Shader "Lightsteam/Temporal"
{
	Cull Off
	HLSLPROGRAM
	#pragma vertex vert
	#pragma fragment frag

	Texture2D source;
	SamplerState sampler_source;
	Texture2D previousImage;
	SamplerState sampler_previousImage;
	Texture2D<float> sceneDepth;
	Texture2D<float> previousDepth;
	Texture2D<float> vectorDepth;
	Texture2D vectors;
	float4 raster; // width, height, jitter X and Y in UV space
	float4 outputGrid; // width, height, history validity, orthographic
	float4 encoding; // History to current scale, current scale
	float4 skyX, skyY, skyZ;

	float3 ToYCoCg(float3 rgb)
	{
		return float3(dot(rgb, float3(.25, .5, .25)), .5 * (rgb.r - rgb.b), .25 * (2 * rgb.g - rgb.r - rgb.b));
	}

	float3 FromYCoCg(float3 color)
	{
		return float3(color.x + color.y - color.z, color.x + color.z, color.x - color.y - color.z);
	}

	// Five bilinear samples approximate a Catmull-Rom reconstruction. Omit
	// the four low-weight corners and renormalize so a flat field stays flat.
	float4 FilterHistory(float2 uv)
	{
		float2 pixel = uv * outputGrid.xy - .5;
		float2 center = floor(pixel);
		float2 t = pixel - center;
		float2 left = -.5 * t * (1 - t) * (1 - t);
		float2 right = -.5 * t * t * (1 - t);
		float2 middle = 1 - left - right;
		float2 offset = t * (.5 + t * (2 - 1.5 * t)) / middle;
		float2 stepUV = 1 / outputGrid.xy;
		float2 base = (center + .5) * stepUV;
		float2 pos = base + offset * stepUV;
		float4 sum = previousImage.SampleLevel(sampler_previousImage, pos, 0) * (middle.x * middle.y);
		sum += previousImage.SampleLevel(sampler_previousImage, float2(base.x - stepUV.x, pos.y), 0) * (left.x * middle.y);
		sum += previousImage.SampleLevel(sampler_previousImage, float2(base.x + 2 * stepUV.x, pos.y), 0) * (right.x * middle.y);
		sum += previousImage.SampleLevel(sampler_previousImage, float2(pos.x, base.y - stepUV.y), 0) * (middle.x * left.y);
		sum += previousImage.SampleLevel(sampler_previousImage, float2(pos.x, base.y + 2 * stepUV.y), 0) * (middle.x * right.y);
		return sum / (1 - (left.x + right.x) * (left.y + right.y));
	}

	float4 vert(float3 position : POSITION, out float2 uv : TEXCOORD0) : SV_Position
	{
		uv = position.xy * .5 + .5;
		return float4(position.xy, 0, 1);
	}

	float4 frag(float2 uv : TEXCOORD0, out float depth : SV_Depth) : SV_Target
	{
		float2 sampleUV = uv + raster.zw;
		int2 at = clamp(int2(sampleUV * raster.xy), 0, int2(raster.xy) - 1);
		float4 current = source.SampleLevel(sampler_source, sampleUV, 0);
		depth = sceneDepth.Load(int3(at, 0));
		if (!outputGrid.z || current.a <= 0) return current;
		float4 velocity = vectors.Load(int3(at, 0));
		float tested = vectorDepth.Load(int3(at, 0));
		bool sky = depth >= 1 && tested >= 1 && velocity.w == 0;
		bool transparent = velocity.w > 0 && velocity.w < .99;
		float2 priorUV = uv - velocity.xy;
		if (sky)
		{
			float3 ray = float3(2 * uv - 1, 1);
			float z = dot(skyZ.xyz, ray);
			if (z <= 0) return current;
			priorUV = .5 + .5 * float2(dot(skyX.xyz, ray), dot(skyY.xyz, ray)) / z;
		}
		else if (velocity.w <= 0 || tested > depth + 2e-6 || (!transparent && abs(tested - depth) > 2e-6))
			return current;
		if (any(priorUV <= 0) || any(priorUV >= 1)) return current;
		float prior = previousDepth.Load(int3(int2(priorUV * outputGrid.xy), 0));
		float expected = 1 - velocity.z;
		float tolerance = outputGrid.w > .5 ? .0003 : max(2e-6, velocity.z * .012);
		// Glass generally leaves the opaque background's depth in both frames.
		// Reject a foreground occluder, but allow a surface behind the glass.
		if (sky && prior < 1) return current;
		if (prior < expected - tolerance || (!transparent && prior > expected + tolerance)) return current;

		float movement = length((uv - priorUV) * outputGrid.xy);
		bool upscale = any(outputGrid.xy > raster.xy);
		float4 history;
		[branch] if (upscale && movement > .01) history = FilterHistory(priorUV);
		else history = previousImage.SampleLevel(sampler_previousImage, priorUV, 0);
		float coverage = saturate(1 - 4 * abs(current.a - saturate(history.a)));
		if (coverage <= 0) return current;
		// Limit history in luminance and chroma separately. A very bright moving
		// highlight should not open a wide RGB interval for stale saturated colors.
		float3 center = ToYCoCg(current.rgb);
		float3 low = center, high = center;
		float3 sum = 0, squares = 0;
		[unroll] for (int y = -1; y <= 1; ++y)
		{
			[unroll] for (int x = -1; x <= 1; ++x)
			{
				int2 p = clamp(at + int2(x, y), 0, int2(raster.xy) - 1);
				float3 color = ToYCoCg(source.Load(int3(p, 0)).rgb);
				low = min(low, color);
				high = max(high, color);
				sum += color;
				squares += color * color;
			}
		}
		float3 mean = sum / 9;
		// Recover contrast softened by the low-resolution source filter without
		// introducing halos outside the sampled neighborhood.
		if (upscale)
		{
			center = clamp(center + .16 * (center - mean), low, high);
			current.rgb = max(0, FromYCoCg(center));
		}
		float3 sigma = sqrt(max(0, squares / 9 - mean * mean));
		float3 radius = sigma * lerp(1.75, 1, saturate(movement / 8));
		low = min(center, max(low, mean - radius));
		high = max(center, min(high, mean + radius));
		float3 previousColor = ToYCoCg(history.rgb * encoding.x);
		float3 priorColor = max(0, FromYCoCg(clamp(previousColor, low, high)));
		float delta = length(current.rgb - priorColor) / (.15 * encoding.y + length(current.rgb) + length(priorColor));
		float weight = lerp(.875, .55, saturate(movement / 8));
		if (transparent)
		{
			// A moving blend combines two velocities. Make the current sample
			// dominant and discard history quickly as the background changes.
			weight = lerp(.45, .08, saturate(movement / 3));
			delta *= 4;
		}
		weight *= coverage * (1 - saturate(delta));
		return float4(lerp(current.rgb, priorColor, weight), current.a);
	}
	ENDHLSL
}
