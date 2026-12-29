Shader "Lightsteam/Grid"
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
