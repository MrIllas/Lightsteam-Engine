Shader "Lightsteam/Resolve"
{
	Cull Off
	ZWrite Off
	HLSLPROGRAM
	#pragma vertex vert
	#pragma fragment frag
	#include "ShaderLibrary/Math.hlsl"

	Texture2D source;
	SamplerState sampler_source;
	float4 crop;
	float4 effects;
	float4 texel;
	float4 grade;
	float4 finish;
	float4 ink;
	float4 paletteInfo;
	float4 balance; // Temperature, tint, premultiplied input, filtered upscale
	float4 swatch0, swatch1, swatch2, swatch3;
	float4 swatch4, swatch5, swatch6, swatch7;
	float4 swatch8, swatch9, swatch10, swatch11;
	float4 swatch12, swatch13, swatch14, swatch15;
	float4 blackPoint; // lift RGB, local exposure
	float4 midPoint; // inverse gamma RGB, LUT size
	float4 whitePoint; // gain RGB, LUT strength
	float4 focal; // near, far, orthographic, focus distance
	float4 optics; // defocus, motion blur, distortion, chromatic aberration
	float4 film; // grain, seed, velocity jitter
	float4 shown; // The part of the image that reaches the output
	Texture2D gradingTable;
	SamplerState sampler_gradingTable;
	Texture2D motionField;
	Texture2D<float> motionDepth;
	Texture2D bloomImage;
	SamplerState sampler_bloomImage;
	Texture2D<float> metering;
	Texture2D<float4> inkMask;
	Texture2D<float> inkDepth;
	Texture2D<float> sceneDepth;
	SamplerState sampler_sceneDepth;

	struct Varyings
	{
		float4 position : SV_Position;
		float2 uv : TEXCOORD0;
	};

	Varyings vert(float3 position : POSITION)
	{
		Varyings output;
		output.position = float4(position.xy, 0, 1);
		output.uv = crop.xy + (position.xy * 0.5 + 0.5) * crop.zw;
		return output;
	}

	float4 ReadColor(float2 uv)
	{
		return source.SampleLevel(sampler_source, uv, 0);
	}

	float Outline(float2 uv)
	{
		float center = sceneDepth.SampleLevel(sampler_sceneDepth, uv, 0);
		float difference = 0;
		float2 offsets[4] = {float2(1, 0), float2(-1, 0), float2(0, 1), float2(0, -1)};
		for (int radius = 1; radius <= int(ink.w); ++radius)
		{
			[unroll]
			for (int i = 0; i < 4; ++i)
			{
				float2 sampleUV = clamp(uv + offsets[i] * radius * texel.xy, .5 * texel.xy, 1 - .5 * texel.xy);
				float other = sceneDepth.SampleLevel(sampler_sceneDepth, sampleUV, 0);
				difference = max(difference, other - center);
			}
		}
		return smoothstep(.015, .08, difference / max(.0001, 1 - center));
	}

	float3 InkNormal(float2 oct)
	{
		float3 n = float3(oct, 1 - abs(oct.x) - abs(oct.y));
		n.xy -= clamp(-n.z, 0, 1) * lerp(-1.0.xx, 1.0.xx, step(0, n.xy));
		return normalize(n);
	}

	float3 Ink(float2 uv, float3 color, float visibleDepth)
	{
		// Temporal reconstruction publishes output-sized depth. The mask remains
		// on the jittered camera raster, so address the exact sample used for depth.
		uint width, height;
		inkMask.GetDimensions(width, height);
		int2 extent = int2(width, height);
		float2 sampleUV = (floor(uv * texel.zw) + .5) * texel.xy + film.zw;
		int2 pixel = clamp(int2(sampleUV * extent), 0, extent - 1);
		float4 center = inkMask.Load(int3(pixel, 0));
		uint mode = uint(center.z) & 3u;
		float depth = inkDepth.Load(int3(pixel, 0));
		// Classify intact surfaces. Discarded wall samples must neither own an
		// outline nor turn into artificial edges on their neighbors.
		if (mode == 1 || depth >= 1 || abs(depth - visibleDepth) > 0.000002) return color;
		float3 normal = InkNormal(center.xy);
		float edge = 0;
		int2 offsets[4] = {int2(1, 0), int2(-1, 0), int2(0, 1), int2(0, -1)};
		for (int radius = 1; radius <= int(ink.w) && edge < 1; ++radius)
		{
			[unroll]
			for (int i = 0; i < 4; ++i)
			{
				int3 other = int3(clamp(pixel + offsets[i] * radius, 0, extent - 1), 0);
				float adjacent = inkDepth.Load(other);
				if (adjacent < depth) continue;
				float4 neighbor = inkMask.Load(other);
				if (any(center.zw != neighbor.zw) || dot(normal, InkNormal(neighbor.xy)) < finish.w)
					edge = 1;
				edge = max(edge, smoothstep(.015, .08, (adjacent - depth) / max(.0001, 1 - depth)));
			}
		}
		float3 tint = mode == 0 ? ink.rgb : (mode == 3 ? 1.0.xxx : 0.0.xxx);
		return lerp(color, tint, finish.y * edge);
	}

	float3 Quantize(float3 color, float2 uv)
	{
		// Choose once per logical pixel, even under a cropped integer upscale.
		const int bayer[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
		uint2 cell = (uint2(uv * texel.zw) + uint2(paletteInfo.zw)) & 3u;
		float threshold = (bayer[cell.x + 4 * cell.y] + 0.5) / 16;
		float dither = paletteInfo.y;
		if (paletteInfo.x <= 0)
		{
			float bands = effects.z - 1;
			float3 values = sqrt(saturate(color)) * bands + (0.5 - threshold) * dither;
			return pow(saturate(round(values) / bands), 2);
		}
		float3 nearest = 0, second = 0;
		float best = 4, runnerUp = 4;
		float4 swatches[16] = {swatch0, swatch1, swatch2, swatch3, swatch4, swatch5, swatch6, swatch7,
			swatch8, swatch9, swatch10, swatch11, swatch12, swatch13, swatch14, swatch15};
		color = saturate(color);
		[unroll]
		for (int i = 0; i < 16; ++i)
		{
			if (i >= int(paletteInfo.x)) break;
			float3 delta = swatches[i].rgb - color;
			float error = dot(delta, delta);
			if (error < best)
			{
				runnerUp = best;
				second = nearest;
				best = error;
				nearest = swatches[i].rgb;
			}
			else if (error < runnerUp)
			{
				runnerUp = error;
				second = swatches[i].rgb;
			}
		}
		if (runnerUp == 4 || dither == 0) return nearest;
		float3 axis = second - nearest;
		float fraction = saturate(dot(color - nearest, axis) / max(0.000001, dot(axis, axis)));
		return fraction * dither > threshold ? second : nearest;
	}

	float EyeDepth(float depth)
	{
		if (focal.z > .5) return lerp(focal.x, focal.y, depth);
		return focal.x * focal.y / max(1e-6, lerp(focal.y, focal.x, depth));
	}

	float4 LensColor(float2 uv)
	{
		float4 pixel = ReadColor(uv);
		if (optics.w > 0)
		{
			float2 radial = uv * 2 - 1;
			float2 shift = radial * dot(radial, radial) * optics.w * texel.xy * 3;
			float4 red = ReadColor(saturate(uv + shift));
			float4 blue = ReadColor(saturate(uv - shift));
			if (abs(red.a - pixel.a) < .01) pixel.r = red.r;
			if (abs(blue.a - pixel.a) < .01) pixel.b = blue.b;
		}
		return pixel;
	}

	float3 LensSample(float2 uv, float3 rgb, float coverage, float eye, float2 offset, float radius)
	{
		float2 sampleUV = clamp(uv + offset * texel.xy, .5 * texel.xy, 1 - .5 * texel.xy);
		float other = EyeDepth(sceneDepth.SampleLevel(sampler_sceneDepth, sampleUV, 0));
		float4 tap = LensColor(sampleUV);
		// Respect silhouettes, including cutouts and the edge of transparent camera targets.
		float accept = 1 - smoothstep(.015, .08, abs(other - eye) / max(.05, eye));
		accept *= 1 - saturate(abs(tap.a - coverage) * 8);
		return lerp(rgb, tap.rgb, accept * saturate(radius));
	}

	float3 BlurLens(float2 uv, float4 pixel, float depth)
	{
		float eye = EyeDepth(depth);
		float radius = min(16, 16 * optics.x * abs(eye - focal.w) / max(.01, eye));
		float2 displacement = 0;
		if (optics.y > 0)
		{
			uint width, height;
			motionField.GetDimensions(width, height);
			int2 size = int2(width, height);
			int2 at = clamp(int2((uv + film.zw) * size), 0, size - 1);
			float4 vectorSample = motionField.Load(int3(at, 0));
			if (vectorSample.w >= .99 && abs(motionDepth.Load(int3(at, 0)) - depth) <= 2e-6)
			{
				displacement = vectorSample.xy * texel.zw * optics.y;
				float span = max(.001, length(displacement));
				displacement *= min(1, 32 / span);
			}
		}
		// Integrate shutter time and aperture in one gather. Every wavelength follows
		// the same path, so enabling one lens effect cannot erase the previous one.
		float blur = max(radius, length(displacement));
		if (blur <= .25) return pixel.rgb;
		float3 sum = pixel.rgb;
		int taps = radius > .25 ? 12 : 8;
		[loop] for (int i = 0; i < taps; ++i)
		{
			float angle = i * 2.39996323;
			float2 disk = float2(cos(angle), sin(angle)) * sqrt((i + .5) / taps);
			float time = (1 + (i * 5) % taps) / float(taps);
			sum += LensSample(uv, pixel.rgb, pixel.a, eye, disk * radius - displacement * time, blur);
		}
		return sum / (taps + 1);
	}

	float LocalStops(float2 uv, float3 straight, float stops)
	{
		float center = log2(max(1e-4, Luminance(straight)));
		float sum = center, total = 1;
		[unroll] for (int i = 0; i < 12; ++i)
		{
			float angle = i * 2.39996323;
			float2 disk = float2(cos(angle), sin(angle)) * ((i + 1) * .006 * texel.w) * texel.xy;
			float4 other = ReadColor(saturate(uv + disk));
			float coverage = balance.z > .5 ? other.a : 1;
			float value = log2(max(1e-4, Luminance(other.rgb) / max(coverage, 1e-4)));
			float weight = exp2(-abs(value - center) * .7) * coverage;
			sum += weight * value;
			total += weight;
		}
		return blackPoint.w * clamp((log2(.18) - sum / total - stops) * .45, -2, 2);
	}

	float3 ApplyTable(float3 color)
	{
		// Horizontal N*N by N strip. Blue selects a slice, red and green address its texels.
		float n = midPoint.w;
		float3 coord = saturate(color) * (n - 1);
		float slice = floor(coord.z);
		float2 uv = (float2(slice * n, 0) + coord.xy + .5) / float2(n * n, n);
		float3 a = gradingTable.SampleLevel(sampler_gradingTable, uv, 0).rgb;
		float3 b = gradingTable.SampleLevel(sampler_gradingTable, uv + float2(1 / n, 0), 0).rgb;
		return lerp(color, lerp(a, b, frac(coord.z)), whitePoint.w);
	}

	float4 FilterEdge(float2 uv, float4 center)
	{
		float2 stepUV = texel.xy;
		float nw = Luminance(ReadColor(uv - stepUV).rgb);
		float ne = Luminance(ReadColor(uv + stepUV * float2(1, -1)).rgb);
		float sw = Luminance(ReadColor(uv + stepUV * float2(-1, 1)).rgb);
		float se = Luminance(ReadColor(uv + stepUV).rgb);
		float lo = min(Luminance(center.rgb), min(min(nw, ne), min(sw, se)));
		float hi = max(Luminance(center.rgb), max(max(nw, ne), max(sw, se)));
		if (hi - lo < max(0.03125, hi * 0.125))
		{
			return center;
		}
		float2 direction = float2(sw + se - nw - ne, nw + sw - ne - se);
		float reduce = max((nw + ne + sw + se) / 32, 0.0078125);
		float scale = min(abs(direction.x), abs(direction.y)) + reduce;
		direction = clamp(direction / scale, -8, 8) * stepUV;
		float4 nearColor = 0.5 * (ReadColor(uv - direction / 6) + ReadColor(uv + direction / 6));
		float4 farColor = 0.5 * nearColor + 0.25 * (ReadColor(uv - direction / 2) + ReadColor(uv + direction / 2));
		float luma = Luminance(farColor.rgb);
		return luma < lo || luma > hi ? nearColor : farColor;
	}

	float4 frag(Varyings input, out float depth : SV_Depth) : SV_Target
	{
		float2 radial = input.uv * 2 - 1;
		float2 lensUV = input.uv;
		if (optics.z != 0)
			lensUV = saturate(input.uv + radial * dot(radial, radial) * optics.z * .08);
		// Copy the same source texel as the color resolve for full-resolution world UI.
		depth = sceneDepth.SampleLevel(sampler_sceneDepth, lensUV, 0);
		// After the player's own final effects, only a copy is left to do.
		if (effects.w > 2.5) return ReadColor(input.uv);
		// The display pass receives an already warped and graded image. Only the
		// original depth needs the lens transform again.
		if (effects.w > 1.5) return FilterEdge(input.uv, ReadColor(input.uv));
		// FXAA taps need bilinear filtering. During point presentation all output
		// pixels belonging to a logical cell must still evaluate the same filter.
		float2 uv = lensUV;
		if (balance.w == 0 && (effects.w > .5 || grade.x > 0))
			uv = (floor(uv * texel.zw) + .5) * texel.xy;
		float4 pixel = LensColor(uv);
		if (effects.w > .5) pixel = FilterEdge(uv, pixel);
		if (optics.x > 0 || optics.y > 0) pixel.rgb = BlurLens(uv, pixel, depth);
		if (grade.x > 0) pixel.rgb += grade.x * bloomImage.SampleLevel(sampler_bloomImage, uv, 0).rgb;
		float stops = effects.x;
		if (finish.z > 0) stops += metering.Load(int3(0, 0, 0));
		// Grade straight color. Applying a tone curve or contrast offset directly
		// to premultiplied values contaminates edges and even empty overlays.
		float coverage = balance.z > .5 ? saturate(pixel.a) : 1;
		float3 straight = coverage > 1e-5 ? pixel.rgb / coverage : 0;
		if (blackPoint.w > 0) stops += LocalStops(uv, straight, stops);
		float3 gain = exp2(float3(balance.x + balance.y * .25, -balance.y * .5, -balance.x + balance.y * .25));
		gain /= max(.001, Luminance(gain));
		float3 c = max(straight * gain * exp2(stops), 0);
		if (effects.y > 0.5)
		{
			c = saturate((c * (2.51 * c + 0.03)) / (c * (2.43 * c + 0.59) + 0.14));
		}
		c = lerp(Luminance(c).xxx, c, grade.z);
		c = max(0, (c - .18) * grade.w + .18);
		if (any(blackPoint.rgb != 0) || any(midPoint.rgb != 1) || any(whitePoint.rgb != 1))
			c = pow(max(0, c * whitePoint.rgb + blackPoint.rgb * (1 - saturate(c))), midPoint.rgb);
		if (midPoint.w > 1) c = ApplyTable(c);
		if (film.x > 0)
		{
			float2 p = input.position.xy + film.y * float2(19, 47);
			float noise = frac(52.982 * frac(dot(p, float2(.06711056, .00583715)))) - .5;
			c = max(0, c + noise * film.x * .12 * sqrt(saturate(Luminance(c))));
		}
		float2 offset = (input.uv - shown.xy) / shown.zw * 2 - 1;
		c *= 1 - finish.x * smoothstep(.15, 2, dot(offset, offset));
		if (finish.y > 0)
		{
			if (finish.w >= -1) c = Ink(lensUV, c, depth);
			else c = lerp(c, ink.rgb, finish.y * Outline(lensUV));
		}
		if (paletteInfo.x > 0 || effects.z >= 2)
		{
			c = Quantize(c, input.uv);
		}
		// Additive particles may contribute radiance at zero coverage.
		if (coverage <= 1e-5) c = pixel.rgb * exp2(stops);
		else c *= coverage;
		return float4(c, pixel.a);
	}
	ENDHLSL
}
