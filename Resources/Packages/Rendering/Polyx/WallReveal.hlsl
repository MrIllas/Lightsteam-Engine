#if !defined(LIGHTSTEAM_WALL_REVEAL_INCLUDED) && !defined(LS_DISABLE_POLYX)
#define LIGHTSTEAM_WALL_REVEAL_INCLUDED

// Blockers share a threshold at a logical pixel regardless of their draw order
// or distance. Sun views and static probes have no reveal targets.
void LS_RevealWall(float4 position)
{
	if (LS_ObjectSettings.y >= 0 || LS_RevealControl.x < 1) return;
	int2 pixel = (GetLogicalPixel(position.xy) + int2(LS_RevealControl.zw)) & 3;
	static const uint threshold[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
	if (threshold[pixel.y * 4 + pixel.x] + 0.5 >= LS_RevealControl.y * 16) return;
	for (int i = 0; i < int(LS_RevealControl.x); ++i)
	{
		float4 target = LS_Reveal[i];
		float2 delta = position.xy - LS_Raster.xy - target.xy;
		if (position.z < target.z && dot(delta, delta) <= target.w) discard;
	}
}

#endif
