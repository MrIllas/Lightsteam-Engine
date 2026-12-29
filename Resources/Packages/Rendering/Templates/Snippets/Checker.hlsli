float2 cell = floor(uv * max(2, 8 + parameter));
float value = frac((cell.x + cell.y) * 0.5) * 2;
return float4(value.xxx, 1);
