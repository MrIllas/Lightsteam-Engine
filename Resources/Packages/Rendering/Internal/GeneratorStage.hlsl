struct LS_Dispatch
{
	uint2 size;
	float time;
	float parameter;
};
[[vk::push_constant]] ConstantBuffer<LS_Dispatch> LS_Parameters;
[[vk::binding(0, 0)]] [[vk::image_format("rgba8")]] RWTexture2D<float4> LS_Output;

[numthreads(8, 8, 1)]
void LS_Generate(uint3 thread : SV_DispatchThreadID)
{
	if (any(thread.xy >= LS_Parameters.size)) return;
	float2 uv = (float2(thread.xy) + 0.5) / float2(LS_Parameters.size);
	LS_Output[thread.xy] = LS_GENERATOR(uv, LS_Parameters.time, LS_Parameters.parameter);
}
