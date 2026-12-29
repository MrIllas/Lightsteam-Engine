PBRSurface surface = (PBRSurface)0;
surface.albedo = base.rgb;
surface.roughness = 0.45;
surface.occlusion = 1;
PBRLayers layers = DefaultPBRLayers(input.tangentWS);
layers.coat = 0.7;
return float4(ShadeLayeredPBR(context, surface, layers), base.a);
