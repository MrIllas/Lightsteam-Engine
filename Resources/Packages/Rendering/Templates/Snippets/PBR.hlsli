PBRSurface surface;
surface.albedo = base.rgb;
surface.metallic = 0;
surface.roughness = 0.5;
surface.occlusion = 1;
surface.emission = 0;
return float4(ShadePBR(context, surface), base.a);
