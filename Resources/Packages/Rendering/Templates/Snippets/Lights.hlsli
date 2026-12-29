float3 lighting = GetIndirectDiffuse(context);
for (int i = 0; i < GetLightCount(context); i++)
{
	LightSample light = GetLight(i, context);
	lighting += light.color * saturate(dot(context.normalWS, light.direction));
}
return float4(base.rgb * lighting, base.a);
