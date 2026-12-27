// Each 16x16 tile has 16 depth slices. Oversubscribed clusters use a complete
// per-view address list so capacity limits never remove a visible contribution.
[[vk::binding(0, 0)]] RWByteAddressBuffer data;
struct Limits
{
	uint columns;
	uint rows;
	uint lights;
	uint capacity;
};
[[vk::push_constant]] ConstantBuffer<Limits> limits;

uint3 Unpack(uint cell)
{
	return uint3(cell & 16383, (cell >> 14) & 16383, cell >> 28);
}

[numthreads(8, 8, 1)]
void Cluster(uint3 cell : SV_DispatchThreadID)
{
	if (cell.x >= limits.columns || cell.y >= limits.rows) return;
	uint index = cell.x + limits.columns * (cell.y + limits.rows * cell.z);
	uint base = limits.columns * limits.rows * 16 * 8;
	uint allLights = base + limits.lights * 80;
	uint list = allLights + 4 * (limits.lights + index * limits.capacity);
	uint count = 0;
	for (uint i = 0; i < limits.lights; ++i)
	{
		uint record = base + i * 80;
		if (index == 0) data.Store(allLights + i * 4, record + 16);
		uint2 bounds = data.Load2(record);
		if (all(cell >= Unpack(bounds.x)) && all(cell <= Unpack(bounds.y)))
		{
			if (count < limits.capacity) data.Store(list + count * 4, record + 16);
			++count;
		}
	}
	if (count > limits.capacity)
	{
		data.Store2(index * 8, uint2(allLights, limits.lights));
	}
	else
	{
		data.Store2(index * 8, uint2(list, count));
	}
}
