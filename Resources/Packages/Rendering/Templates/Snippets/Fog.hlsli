float sceneZ = SampleSceneDepth(sceneDepth, sampler_sceneDepth, input.uv);
graded = ApplyFog(graded, float3(0.65, 0.78, 0.88), LinearEyeDepth(sceneZ), 0.02);
