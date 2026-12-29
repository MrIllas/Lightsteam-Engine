#pragma deform Wind
#pragma bounds 0.05
void Wind(inout SurfaceVertex vertex, float time)
{
	vertex.position.x += 0.05 * sin(time * 2 + vertex.position.z) * saturate(vertex.uv.y);
}
